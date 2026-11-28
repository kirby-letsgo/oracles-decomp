// Instrumentation for the issue #50 Linux test build.
static FILE *probe_log;
static Uint64 probe_next;
static unsigned probe_frames;
static int probe_peak;
static SDL_Process *probe_player;

static SDL_AudioStream *probe_open(const char *cache, float gain) {
  const char *downloads = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS);
  char path[1400];
  if (downloads) {
    snprintf(path, sizeof path, "%s/Oracles-audio-test.txt", downloads);
    probe_log = fopen(path, "w");
  }
  if (!probe_log) {
    snprintf(path, sizeof path, "%s/Oracles-audio-test.txt", cache);
    probe_log = fopen(path, "w");
  }
  if (!probe_log) probe_log = stderr;
  fprintf(probe_log, "Oracles issue 50. Times are milliseconds since app start.\n");
  fprintf(probe_log, "driver=%s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "(none)");
  SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, APU_SAMPLE_RATE};
  SDL_AudioStream *audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
  if (!audio) {
    fprintf(probe_log, "open failed: %s\n", SDL_GetError());
  } else {
    if (!SDL_SetAudioStreamGain(audio, gain)) fprintf(probe_log, "gain failed: %s\n", SDL_GetError());
    if (!SDL_ResumeAudioStreamDevice(audio)) fprintf(probe_log, "resume failed: %s\n", SDL_GetError());
    const char *device = SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(audio));
    fprintf(probe_log, "output=%s\n", device ? device : "(unknown)");
  }
  fflush(probe_log);
  probe_next = probe_frames = probe_peak = 0;
  return audio;
}

static void probe_play(SDL_AudioStream *audio, const Sint16 *samples, unsigned frames) {
  for (unsigned i = 0; i < 2 * frames; i++) {
    int amplitude = abs(samples[i]);
    if (amplitude > probe_peak) probe_peak = amplitude;
  }
  if (SDL_PutAudioStreamData(audio, samples, (int)frames * 4)) probe_frames += frames;
  else if (probe_frames == 0) fprintf(probe_log, "queue failed: %s\n", SDL_GetError());
}

static void probe_tick(SDL_AudioStream *audio) {
  Uint64 now = SDL_GetTicks();
  if (now < probe_next) return;
  probe_next = now + 1000;
  if (probe_player) {
    int status;
    if (SDL_WaitProcess(probe_player, false, &status)) {
      fprintf(probe_log, "%llu external tone exit=%d\n", (unsigned long long)now, status);
      SDL_DestroyProcess(probe_player);
      probe_player = NULL;
    }
  }
  fprintf(probe_log, "%llu frames_submitted=%u peak=%d queued_bytes=%d paused=%d gain=%.2f\n",
          (unsigned long long)now, probe_frames, probe_peak, audio ? SDL_GetAudioStreamQueued(audio) : -1,
          audio ? SDL_AudioStreamDevicePaused(audio) : -1, audio ? SDL_GetAudioStreamGain(audio) : 0);
  fflush(probe_log);
  probe_peak = 0;
  probe_frames = 0;
}

// This client uses the system audio server independently of SDL, like the reporter's browser.
static void probe_wake(void) {
  if (probe_player) return;
  char wav[1400];
  const char *appdir = getenv("APPDIR");
  snprintf(wav, sizeof wav, "%s/usr/share/oracles/wake.wav", appdir ? appdir : ".");
  const char *const pw[] = {"pw-play", wav, NULL};
  const char *const pulse[] = {"paplay", wav, NULL};
  probe_player = SDL_CreateProcess(pw, false);
  if (!probe_player) probe_player = SDL_CreateProcess(pulse, false);
  fprintf(probe_log, "%llu external tone %s\n", (unsigned long long)SDL_GetTicks(),
          probe_player ? "started" : SDL_GetError());
  fflush(probe_log);
}

static void probe_close(void) {
  if (probe_player) { SDL_DestroyProcess(probe_player); probe_player = NULL; }
  fflush(probe_log);
  if (probe_log != stderr) fclose(probe_log);
  probe_log = NULL;
}

// Exercise the same output path on an isolated virtual sink without needing a game ROM.
static int probe_selftest(void) {
  if (!SDL_Init(SDL_INIT_AUDIO)) return 1;
  SDL_AudioStream *audio = probe_open(".", 1.0f);
  bool drained = false;
  if (audio) {
    Sint16 samples[2 * 512];
    unsigned phase = 0;
    for (int i = 0; i < 300; i++) {
      for (int j = 0; j < 512; j++, phase++)
        samples[2*j] = samples[2*j+1] = (phase / 50 % 2) ? 1200 : -1200;
      if (SDL_GetAudioStreamQueued(audio) < 8192) probe_play(audio, samples, 512);
      probe_tick(audio);
      if (i == 150) probe_wake();
      SDL_Delay(10);
    }
    SDL_FlushAudioStream(audio);
    SDL_Delay(500);
    drained = SDL_GetAudioStreamQueued(audio) == 0;
    SDL_DestroyAudioStream(audio);
  }
  probe_close();
  SDL_Quit();
  return drained ? 0 : 1;
}
