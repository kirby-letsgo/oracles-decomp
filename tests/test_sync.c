#include "unit.h"
#include "sync/sha256.h"
#include "sync/sync.h"
#include "sync/update.h"

static void sha256_matches_the_standard_vectors(void) {
  char h[65];
  sha256_hex((const uint8_t *)"abc", 3, h);
  ASSERT(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";   // 56 bytes: two padding blocks
  sha256_hex((const uint8_t *)m, strlen(m), h);
  ASSERT(!strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}

static SyncRemote remote(int version, const char *sha, int format, int64_t updated) {
  SyncRemote r = {"seasons", "sram.sav", version, "", format, updated, "phone"};
  snprintf(r.sha, sizeof r.sha, "%s", sha);
  return r;
}

static void decide_covers_every_case(void) {
  SyncRemote r = remote(3, "bbb", -1, 1000);
  SyncRecord last = {"seasons", "sram.sav", 3, "aaa"};
  SyncInput in = {.local = true, .local_sha = "aaa", .local_mtime = 500, .ask_on_conflict = true};
  ASSERT_EQ(sync_decide(&in), SYNC_UPLOAD);                       // only here
  in.local = false; in.remote = &r;
  ASSERT_EQ(sync_decide(&in), SYNC_DOWNLOAD);                     // only on the server
  in.local = true; snprintf(in.local_sha, 65, "bbb");
  ASSERT_EQ(sync_decide(&in), SYNC_KEEP);                         // the same bytes on both
  snprintf(in.local_sha, 65, "ccc");
  ASSERT_EQ(sync_decide(&in), SYNC_ASK);                          // a new device with its own save
  in.last = &last;
  snprintf(in.local_sha, 65, "aaa"); r.version = 3;
  ASSERT_EQ(sync_decide(&in), SYNC_KEEP);                         // nothing changed since the last sync
  snprintf(in.local_sha, 65, "ddd");
  ASSERT_EQ(sync_decide(&in), SYNC_UPLOAD);                       // played here
  snprintf(in.local_sha, 65, "aaa"); r.version = 4;
  ASSERT_EQ(sync_decide(&in), SYNC_DOWNLOAD);                     // played elsewhere
  snprintf(in.local_sha, 65, "ddd");
  ASSERT_EQ(sync_decide(&in), SYNC_ASK);                          // played in both places
  in.ask_on_conflict = false;
  ASSERT_EQ(sync_decide(&in), SYNC_DOWNLOAD);                     // settings: the server's is newer
  in.local_mtime = 2000;
  ASSERT_EQ(sync_decide(&in), SYNC_UPLOAD);
}

static void states_need_the_same_format(void) {
  SyncRemote r = remote(2, "bbb", 5, 1000);
  SyncInput in = {.local = false, .remote = &r, .is_state = true, .local_format = 6, .ask_on_conflict = true};
  ASSERT_EQ(sync_decide(&in), SYNC_KEEP);                         // another build's state is not fetched
  in.local_format = 5;
  ASSERT_EQ(sync_decide(&in), SYNC_DOWNLOAD);
  in.local = true; in.local_format = 6; snprintf(in.local_sha, 65, "ccc");
  ASSERT_EQ(sync_decide(&in), SYNC_UPLOAD);                       // ours replaces it
}

static void manifest_and_records_parse(void) {
  SyncRemote r[4];
  const char *text = "seasons sram.sav 2 aaaa - 1790443843 Sara's Pixel 8\nages state_1 1 bbbb 7 1790443900 \n\n";
  ASSERT_EQ(sync_parse_manifest(text, r, 4), 2);
  ASSERT(!strcmp(r[0].device, "Sara's Pixel 8"));
  ASSERT_EQ(r[0].format, -1);
  ASSERT_EQ(r[1].format, 7);
  SyncRemote early[1];
  ASSERT_EQ(sync_parse_manifest("ages state_1 1 bbbb 25360480 1790443900 x\n", early, 1), 1);
  ASSERT_EQ(early[0].format, 25360480 & ~(1 << 23));         // an early build's number still matches
  ASSERT_EQ(r[1].updated, 1790443900);
  ASSERT(sync_find_remote(r, 2, "ages", "state_1") == &r[1]);
  ASSERT(sync_find_remote(r, 2, "ages", "sram.sav") == NULL);

  SyncRecord rec[4];
  int n = sync_set_record(rec, 0, 4, "seasons", "sram.sav", 2, "aaaa");
  n = sync_set_record(rec, n, 4, "ages", "state_1", 1, "bbbb");
  n = sync_set_record(rec, n, 4, "seasons", "sram.sav", 3, "cccc");
  ASSERT_EQ(n, 2);
  char buf[512];
  sync_format_records(rec, n, buf, sizeof buf);
  SyncRecord back[4];
  ASSERT_EQ(sync_parse_records(buf, back, 4), 2);
  ASSERT_EQ(sync_find_record(back, 2, "seasons", "sram.sav")->version, 3);
  ASSERT(!strcmp(sync_find_record(back, 2, "seasons", "sram.sav")->sha, "cccc"));
}

static void codes_normalize(void) {
  char c[17], f[20];
  ASSERT(sync_normalize_code("4827-1930 5561.0284", c));
  ASSERT(!strcmp(c, "4827193055610284"));
  ASSERT(!sync_normalize_code("4827-1930-5561-028", c));
  ASSERT(!sync_normalize_code("4827-1930-5561-02845", c));
  ASSERT(!sync_normalize_code("4827-1930-5561-028x", c));
  sync_format_code("4827193055610284", f);
  ASSERT(!strcmp(f, "4827-1930-5561-0284"));
}

static void failed_syncs_retry_with_backoff(void) {
  SyncRetry r = {0};
  ASSERT(!sync_retry_due(&r, 0));
  sync_retry_note(&r, false, 1000);
  ASSERT(!sync_retry_due(&r, 5999));
  ASSERT(sync_retry_due(&r, 6000));
  sync_retry_note(&r, false, 6000);
  ASSERT(!sync_retry_due(&r, 15999));
  ASSERT(sync_retry_due(&r, 16000));
  for (int i = 0; i < 20; i++) sync_retry_note(&r, false, 100000);
  ASSERT_EQ(r.next_ms, 400000);                                  // never more than 5 minutes apart
  sync_retry_note(&r, true, 400000);
  ASSERT(!sync_retry_due(&r, 1000000));
}

static void versions_compare_and_tags_parse(void) {
  ASSERT(update_compare("v1.0.0", "") > 0);                     // a build without a version is offered any release
  ASSERT(update_compare("v1.0.0", "1.0.0") == 0);
  ASSERT(update_compare("v1.0", "1.0.0") == 0);
  ASSERT(update_compare("v1.0.1", "1.0.0") > 0);
  ASSERT(update_compare("v1.10.0", "1.9.3") > 0);               // numbers, not text
  ASSERT(update_compare("v0.9.0", "1.0.0") < 0);
  // shaped like GitHub's answer: the release's own name, an uploader, two assets, a body with quotes
  const char *json =
      "{\n  \"tag_name\": \"v1.2.0\",\n  \"name\": \"Oracles 1.2.0\",\n  \"assets\": [\n"
      "    {\"name\": \"Oracles-v1.2.0-macOS.dmg\", \"uploader\": {\"login\": \"x\"}, \"size\": 20,\n"
      "     \"digest\": \"sha256:1111111111111111111111111111111111111111111111111111111111111111\",\n"
      "     \"browser_download_url\": \"https://github.com/o/r/releases/download/v1.2.0/Oracles-v1.2.0-macOS.dmg\"},\n"
      "    {\"name\": \"Oracles-linux-x86_64.AppImage\", \"uploader\": {\"login\": \"x\"}, \"size\": 10,\n"
      "     \"digest\": \"sha256:fb7360e01cebca9109e6a9045a326027b66492ad6a90d0a52d35b922896ac860\",\n"
      "     \"browser_download_url\": \"https://github.com/o/r/releases/download/v1.2.0/Oracles-linux-x86_64.AppImage\"}\n"
      "  ],\n  \"body\": \"say \\\"name\\\": \\\"Oracles-x.apk\\\"\"\n}";
  UpdateRelease r;
  ASSERT(update_parse_latest(json, "Oracles-linux-x86_64.AppImage", &r));
  ASSERT(!strcmp(r.tag, "v1.2.0"));
  ASSERT(!strcmp(r.url, "https://github.com/o/r/releases/download/v1.2.0/Oracles-linux-x86_64.AppImage"));
  ASSERT(!strcmp(r.sha256, "fb7360e01cebca9109e6a9045a326027b66492ad6a90d0a52d35b922896ac860"));
  ASSERT(update_parse_latest(json, "Oracles-macOS.dmg", &r));
  ASSERT(!strcmp(r.url, "https://github.com/o/r/releases/download/v1.2.0/Oracles-v1.2.0-macOS.dmg"));
  ASSERT(!strcmp(r.sha256, "1111111111111111111111111111111111111111111111111111111111111111"));
  ASSERT(update_parse_latest(json, "Oracles-x.apk", &r));       // only in the body: no file to fetch
  ASSERT(!strcmp(r.tag, "v1.2.0") && !r.url[0] && !r.sha256[0]);
  // the digest belongs to its own asset, not the next one's
  ASSERT(update_parse_latest("{\"tag_name\": \"v1.3.0\", \"assets\": [{\"name\": \"a\"}, {\"name\": \"b\", \"digest\": \"sha256:"
                             "2222222222222222222222222222222222222222222222222222222222222222\"}]}", "a", &r));
  ASSERT(!strcmp(r.tag, "v1.3.0") && !r.sha256[0]);
  ASSERT(update_parse_latest("{\"tag_name\":\"v1.2.0\",\"assets\":[{\"name\":\"Oracles-v1.1.0-android.apk\","
                             "\"browser_download_url\":\"https://example.com/older.apk\"}]}", "Oracles-android.apk", &r));
  ASSERT(!r.url[0] && !r.sha256[0]);
  ASSERT(!update_parse_latest("{\"message\": \"Not Found\"}", "a", &r));
  ASSERT(!update_parse_latest("{\"tag_name\": \"v1/../x\"}", "a", &r));   // it goes into a URL
  ASSERT(!update_parse_latest("{\"tag_name\": \"v1.0.0", "a", &r));
  ASSERT(!update_parse_latest("{\"tag_name\": \"v1.0.0-much-too-long-for-a-tag\"}", "a", &r));
}

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>

static bool file_is(const char *path, const char *want) {
  char buf[64] = {0};
  FILE *f = fopen(path, "rb");
  size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
  if (f) fclose(f);
  return n == strlen(want) && !memcmp(buf, want, n);
}

static void installs_replace_the_appimage(void) {
  char dir[] = "/tmp/oracles-update-XXXXXX", path[64], tmp[80], err[64], sha[65];
  ASSERT(mkdtemp(dir));
  snprintf(path, sizeof path, "%s/Oracles.AppImage", dir);
  snprintf(tmp, sizeof tmp, "%s.new", path);
  FILE *f = fopen(path, "wb");
  fputs("old", f);
  fclose(f);
  chmod(path, 0700);
  const uint8_t elf[] = "\x7f" "ELF new";
  size_t n = sizeof elf - 1;
  sha256_hex(elf, n, sha);
  ASSERT(!update_install(path, (const uint8_t *)"<html>", 6, sha, err, sizeof err));   // an error page, not the file
  ASSERT(!strcmp(err, "not an AppImage"));
  ASSERT(!update_install(path, elf, n, "0000000000000000000000000000000000000000000000000000000000000000", err, sizeof err));
  ASSERT(!strcmp(err, "download damaged"));
  ASSERT(file_is(path, "old"));
  ASSERT(update_install(path, elf, n, sha, err, sizeof err));
  ASSERT(file_is(path, "\x7f" "ELF new"));
  struct stat st;
  ASSERT(stat(path, &st) == 0 && (st.st_mode & 0777) == 0711);  // its own mode, executable by all
  ASSERT(access(tmp, F_OK) != 0);
  chmod(dir, 0500);                                             // a folder the player can't write
  if (access(dir, W_OK) != 0) {                                 // (root writes anyway)
    ASSERT(!update_install(path, elf, n, sha, err, sizeof err));
    ASSERT(file_is(path, "\x7f" "ELF new"));
  }
  chmod(dir, 0700);
  unlink(path);
  rmdir(dir);
}
#endif

int main(void) {
  RUN(sha256_matches_the_standard_vectors);
  RUN(decide_covers_every_case);
  RUN(states_need_the_same_format);
  RUN(manifest_and_records_parse);
  RUN(codes_normalize);
  RUN(failed_syncs_retry_with_backoff);
  RUN(versions_compare_and_tags_parse);
#ifndef _WIN32
  RUN(installs_replace_the_appimage);
#endif
  return 0;
}
