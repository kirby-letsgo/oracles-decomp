package org.oracles;

import android.widget.FrameLayout;
import android.content.Context;
import android.content.SharedPreferences;
import android.widget.Switch;
import android.widget.SeekBar;
import android.content.res.ColorStateList;
import android.graphics.Color;
import java.util.Locale;
import android.graphics.Typeface;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.os.Handler;
import android.widget.ScrollView;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.text.InputType;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import java.nio.charset.StandardCharsets;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.ImageView;

final class CompanionScreen extends FrameLayout {
    interface SelectionListener { void selected(int tab); }

    interface TypingListener { void editing(boolean active); }
    private final TypingListener typing;
    private boolean editing;
    private EditText passwordField;
    private final SelectionListener listener;
    private final Typeface menuFont;
    private static final int INVENTORY = 0, MAP = 1, GUIDE = 2, ACHIEVEMENTS = 3, SETTINGS = 4;
    private static final String[] TAB_NAMES = {"Inventory", "Map", "Guide", "Achievements"};
    private static final String[] THEME_NAMES = {"Parchment", "Forest", "Black", "Custom"};
    private static final int[] BACKGROUNDS = {0xfff1e6be, 0xff19261f, 0xff000000};
    private final SharedPreferences preferences;
    private final Button[] tabButtons = new Button[SETTINGS + 1];
    private static final int CUSTOM = 3;
    private int theme, visibleTabs, customColor;
    private ScrollView settingsPage, awardPage;
    private LinearLayout awardRows;
    private int awardRevision;
    private static native String[] achievements(int revision);
    private static native int[] achievementBadge(int revision, int index);
    private ImageView[] badgeViews = new ImageView[0];
    private static native boolean signIn(byte[] name, byte[] password);
    private static native void retryAchievements();
    private final LinearLayout container;
    private int tab;
    private WalkthroughView guide;
    private ScrollView library;
    private TextView libraryHint, libraryTitle;
    private Button libraryBack;
    private int manualGuide;
    private TextView page;
    private LinearLayout items, slots;
    private ScrollView scroll;
    private int[] snapshot;
    private int selected, pendingTicket, pendingSlot, pendingItem, flashedSlot = -1;
    private final Runnable endFlash = () -> {
        flashedSlot = -1;
        if (tab == INVENTORY) render();
    };
    private CompanionMapView mapImage;
    private LinearLayout floorButtons;
    private int selectedFloor, previousDungeon = -1, previousLinkFloor = -1;
    private int currentGuideGame = -1;
    private static native int guideGame();
    private static final int MAP_REVISION = 0, MAP_PLANE = 1, MAP_ROOM = 2, MAP_GAME = 3,
            MAP_WIDTH = 4, MAP_HEIGHT = 5, MAP_DUNGEON = 6, MAP_LINK_FLOOR = 7,
            MAP_BASE_FLOOR = 8, MAP_VISIBLE = 9, MAP_FLOORS = 10, MAP_PIXELS = 11;
    private int[] mapSnapshot;
    private static native int[] worldMap(int revision);
    private static final int SLOT_LABELS = 10, HEADER = SLOT_LABELS + 6;
    private static final int RECORD = 259;
    private static String slotLabel(int glyph) {
        switch (glyph) {
            case 1: return "×";
            case 2: return "○";
            case 3: return "□";
            case 4: return "△";
            default: return Character.toString((char) glyph);
        }
    }
    private static final String[] NAMES = {"", "Shield", "Punch", "Bombs", "Cane of Somaria",
        "Sword", "Boomerang", "Rod of Seasons", "Magnet Gloves", "", "Switch Hook", "",
        "Biggoron's Sword", "Bombchus", "Flute", "Seed Shooter", "", "Harp of Ages", "",
        "Slingshot", "", "Shovel", "Power Bracelet", "Roc's Feather", "", "Seed Satchel"};
    private static native int[] inventory(int revision);
    private static native int assign(int revision, int slot, int item);
    private final Handler handler = new Handler(android.os.Looper.getMainLooper());
    private final Runnable poll = new Runnable() {
        @Override public void run() {
            if (tab == ACHIEVEMENTS) {
                renderAchievements();
                updateBadges();
            } else if (tab == GUIDE) {
                int game = guideGame();
                if (game != currentGuideGame) {
                    currentGuideGame = game;
                    renderGuide();
                }
            } else if (tab == MAP) {
                int[] changed = worldMap(mapSnapshot == null ? -1 : mapSnapshot[MAP_REVISION]);
                if (changed != null) {
                    mapSnapshot = changed;
                    renderMap();
                }
            } else if (tab == INVENTORY) {
                int[] changed = inventory(snapshot == null ? -1 : snapshot[0]);
                if (changed != null) {
                    snapshot = changed;
                    if (pendingTicket != 0 && Math.abs(changed[8]) == pendingTicket) {
                        if (changed[8] > 0) {
                            flashedSlot = pendingSlot;
                            if (selected == pendingItem) selected = 0;
                            handler.removeCallbacks(endFlash);
                            handler.postDelayed(endFlash, 700);
                        }
                        pendingTicket = 0;
                    }
                    if (changed[1] == 0) pendingTicket = 0;
                    render();
                }
            }
            handler.postDelayed(this, 160);
        }
    };

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        handler.post(poll);
    }

    @Override protected void onDetachedFromWindow() {
        stopTyping();
        handler.removeCallbacks(poll);
        handler.removeCallbacks(endFlash);
        flashedSlot = -1;
        if (guide != null) guide.close();
        super.onDetachedFromWindow();
    }

    CompanionScreen(Context context, int tab, SelectionListener listener, TypingListener typing) {
        super(context);
        this.typing = typing;
        menuFont = Typeface.createFromAsset(context.getAssets(), "VT323-Regular.ttf");
        preferences = context.getSharedPreferences("companion", Context.MODE_PRIVATE);
        visibleTabs = preferences.getInt("visibleTabs", 7) & 7;
        if (preferences.getBoolean("showAwards", true)) visibleTabs |= 1 << ACHIEVEMENTS;
        theme = preferences.getInt("theme", 0);
        customColor = preferences.getInt("customColor", 0xff283850) | 0xff000000;
        if (theme < 0 || theme >= THEME_NAMES.length) theme = 0;
        this.tab = tab == SETTINGS || tabVisible(tab) ? tab : firstTab();
        this.listener = listener;
        LinearLayout root = new LinearLayout(context);
        root.setOrientation(LinearLayout.VERTICAL);
        // Some secondary displays keep their system bars visible over a presentation.
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            view.setPadding(insets.getStableInsetLeft(), insets.getStableInsetTop(),
                    insets.getStableInsetRight(), insets.getStableInsetBottom());
            return insets;
        });
        container = root;
        LinearLayout tabs = new LinearLayout(context);
        tabs.setBackgroundColor(0xff233831);
        root.addView(tabs);
        for (int i = 0; i < TAB_NAMES.length; i++) tabButtons[i] = addTab(tabs, TAB_NAMES[i], i);
        tabButtons[SETTINGS] = addTab(tabs, "⚙", SETTINGS);
        tabButtons[SETTINGS].setContentDescription("Second screen settings");
        page = new TextView(context);
        page.setGravity(Gravity.CENTER);
        page.setTextColor(0xff283c34);
        page.setTextSize(28);
        page.setTypeface(menuFont);
        root.addView(page);
        mapImage = new CompanionMapView(context);
        root.addView(mapImage, new LinearLayout.LayoutParams(-1, 0, 1));
        floorButtons = new LinearLayout(context);
        root.addView(floorButtons);
        scroll = new ScrollView(context);
        items = new LinearLayout(context);
        items.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(items);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        slots = new LinearLayout(context);
        root.addView(slots);
        library = buildLibrary(context);
        root.addView(library, new LinearLayout.LayoutParams(-1, 0, 1));
        libraryBack = new Button(context);
        libraryBack.setAllCaps(false);
        libraryBack.setText("‹  Walkthrough library");
        libraryBack.setOnClickListener(v -> { manualGuide = 0; render(); });
        root.addView(libraryBack);
        awardPage = new ScrollView(context);
        awardRows = new LinearLayout(context);
        awardRows.setOrientation(LinearLayout.VERTICAL);
        awardRows.setPadding(dp(16), 0, dp(16), dp(16));
        awardPage.addView(awardRows);
        root.addView(awardPage, new LinearLayout.LayoutParams(-1, 0, 1));
        settingsPage = new ScrollView(context);
        root.addView(settingsPage, new LinearLayout.LayoutParams(-1, 0, 1));
        addView(root);
        render();
    }

    private int dp(int value) {
        return Math.round(value * getContext().getResources().getDisplayMetrics().density);
    }

    private ScrollView buildLibrary(Context context) {
        ScrollView panel = new ScrollView(context);
        panel.setFillViewport(true);
        panel.setBackgroundColor(0xff233831);
        LinearLayout outer = new LinearLayout(context);
        outer.setGravity(Gravity.CENTER);
        outer.setPadding(dp(16), dp(14), dp(16), dp(14));
        panel.addView(outer);
        LinearLayout content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        int available = context.getResources().getDisplayMetrics().widthPixels - dp(32);
        outer.addView(content, new LinearLayout.LayoutParams(Math.min(dp(432), available), -2));
        libraryTitle = new TextView(context);
        libraryTitle.setText("Walkthrough library");
        libraryTitle.setTypeface(menuFont);
        libraryTitle.setTextColor(0xffffedc4);
        libraryTitle.setTextSize(32);
        content.addView(libraryTitle);
        libraryHint = new TextView(context);
        libraryHint.setTextColor(0xffd0ddd1);
        libraryHint.setTextSize(15);
        libraryHint.setPadding(0, dp(3), 0, dp(12));
        content.addView(libraryHint);
        addGameChoice(content, "Oracle of Ages", 1, 0xffcbdaf1);
        addGameChoice(content, "Oracle of Seasons", 2, 0xfff3d596);
        return panel;
    }

    private void addGameChoice(LinearLayout content, String label, int game, int color) {
        Button choice = new Button(getContext());
        choice.setAllCaps(false);
        choice.setText(label + "   ›");
        choice.setContentDescription("Read the " + label + " walkthrough");
        choice.setTextSize(23);
        choice.setTextColor(0xff22362e);
        choice.setTypeface(menuFont);
        choice.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        choice.setPadding(dp(18), 0, dp(12), 0);
        android.graphics.drawable.GradientDrawable shape = new android.graphics.drawable.GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(6));
        choice.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(0x30233831), shape, null));
        choice.setOnClickListener(v -> {
            manualGuide = game;
            tab = GUIDE;
            listener.selected(tab);
            render();
        });
        LinearLayout.LayoutParams size = new LinearLayout.LayoutParams(-1, dp(52));
        size.topMargin = dp(6);
        content.addView(choice, size);
    }

    private void showLibrary() {
        libraryHint.setText(tab == GUIDE ? "Choose a game to read its guide."
                : tab == MAP ? "Open a save on the game screen to see your map, or read a guide here."
                : "Open a save on the game screen to see your items, or read a guide here.");
        page.setVisibility(View.GONE);
        scroll.setVisibility(View.GONE);
        slots.setVisibility(View.GONE);
        mapImage.setVisibility(View.GONE);
        floorButtons.setVisibility(View.GONE);
        libraryBack.setVisibility(View.GONE);
        if (guide != null) guide.setVisibility(View.GONE);
        if (tabVisible(GUIDE)) {
            library.setVisibility(View.VISIBLE);
        } else {
            library.setVisibility(View.GONE);
            page.setVisibility(View.VISIBLE);
            page.setText(tab == MAP ? "Open a save to see your map." : "Open a save to see your items.");
        }
    }

    private Button addTab(LinearLayout tabs, String label, int next) {
        Button button = new Button(getContext());
        button.setText(label);
        button.setAllCaps(false);
        button.setSingleLine();
        button.setTextSize(next == SETTINGS ? 23 : 14);
        if (next != SETTINGS) {
            button.setTypeface(menuFont);
            button.setAutoSizeTextTypeUniformWithConfiguration(12, 22, 1, android.util.TypedValue.COMPLEX_UNIT_SP);
        }
        if (next == ACHIEVEMENTS) button.setContentDescription("Achievements");
        button.setMinWidth(0);
        button.setPadding(dp(2), 0, dp(2), 0);
        button.setMinHeight(Math.round(52 * getContext().getResources().getDisplayMetrics().density));
        button.setOnClickListener(v -> {
            stopTyping();
            tab = next;
            listener.selected(tab);
            render();
        });
        tabs.addView(button, next == SETTINGS ? new LinearLayout.LayoutParams(dp(48), -2)
                : new LinearLayout.LayoutParams(0, -2, next == ACHIEVEMENTS ? 1.6f : next == INVENTORY ? 1.25f : 1));
        return button;
    }

    private void render() {
        library.setVisibility(View.GONE);
        libraryBack.setVisibility(View.GONE);
        boolean map = tab == MAP;
        page.setTextSize(map ? 20 : 18);
        container.setBackgroundColor(backgroundColor());
        int text = textColor();
        page.setTextColor(text);
        library.setBackgroundColor(backgroundColor());
        libraryTitle.setTextColor(text);
        libraryHint.setTextColor(text);
        if (guide != null) guide.setStatusColor(text);
        for (int i = 0; i < tabButtons.length; i++) {
            tabButtons[i].setVisibility(i == SETTINGS || tabVisible(i) ? View.VISIBLE : View.GONE);
            styleTab(tabButtons[i], tab == i);
        }
        awardPage.setVisibility(tab == ACHIEVEMENTS ? View.VISIBLE : View.GONE);
        settingsPage.setVisibility(tab == SETTINGS ? View.VISIBLE : View.GONE);
        scroll.setVisibility(tab == INVENTORY ? View.VISIBLE : View.GONE);
        slots.setVisibility(tab == INVENTORY ? View.VISIBLE : View.GONE);
        mapImage.setVisibility(map ? View.VISIBLE : View.GONE);
        floorButtons.setVisibility(View.GONE);
        if (guide != null) guide.setVisibility(tab == GUIDE ? View.VISIBLE : View.GONE);
        page.setVisibility(View.VISIBLE);
        if (tab == ACHIEVEMENTS) {
            page.setVisibility(View.GONE);
            awardRevision = -1;
            renderAchievements();
            return;
        }
        if (tab == SETTINGS) {
            page.setVisibility(View.GONE);
            renderSettings();
            return;
        }
        if (tab == GUIDE) {
            renderGuide();
            return;
        }
        if (map) {
            renderMap();
            return;
        }
        items.removeAllViews();
        slots.removeAllViews();
        if (snapshot == null || snapshot[1] == 0) {
            selected = 0;
            showLibrary();
            return;
        }
        if (snapshot.length == HEADER) {
            selected = 0;
            page.setText("No items yet");
            return;
        }
        boolean found = false;
        for (int pos = HEADER; pos < snapshot.length; pos += RECORD) found |= snapshot[pos] == selected;
        if (!found) selected = 0;
        boolean canEquip = snapshot[1] > 0;
        if (canEquip) {
            page.setVisibility(View.GONE);
        } else {
            page.setText("Inventory · Equipping paused");
        }
        int available = getContext().getResources().getDisplayMetrics().widthPixels;
        int columns = Math.max(3, Math.min(4, available / dp(118)));
        items.setPadding(dp(4), dp(4), dp(4), dp(4));
        LinearLayout row = null;
        for (int pos = HEADER, i = 0; pos < snapshot.length; pos += RECORD, i++) {
            int id = snapshot[pos], count = snapshot[pos + 1];
            if (i % columns == 0) {
                row = new LinearLayout(getContext());
                items.addView(row);
            }
            Button button = new Button(getContext());
            button.setAllCaps(false);
            button.setTextSize(14);
            button.setPadding(dp(2), dp(5), dp(2), dp(4));
            button.setText(name(id) + (count < 0 ? "" : " ×" + count));
            Bitmap image = Bitmap.createBitmap(snapshot, pos + 2, 16, 16, 16, Bitmap.Config.ARGB_8888);
            BitmapDrawable sprite = new BitmapDrawable(getContext().getResources(), image);
            sprite.setFilterBitmap(false);
            int size = dp(44);
            sprite.setBounds(0, 0, size, size);
            button.setCompoundDrawables(null, sprite, null, null);
            button.setSelected(id == selected);
            button.setBackgroundColor(id == selected ? 0xffefd58c : theme == 0 ? 0xfff8efd4 : 0xff304137);
            button.setTextColor(id == selected || theme == 0 ? 0xff25382d : 0xfff5efda);
            button.setOnClickListener(v -> { selected = id; render(); });
            LinearLayout.LayoutParams cell = new LinearLayout.LayoutParams(0, -2, 1);
            cell.setMargins(dp(2), dp(2), dp(2), dp(2));
            row.addView(button, cell);
            if (pos + RECORD >= snapshot.length) {
                for (int k = i % columns + 1; k < columns; k++)
                    row.addView(new View(getContext()), new LinearLayout.LayoutParams(0, 0, 1));
            }
        }
        int slotCount = Math.abs(snapshot[1]);
        boolean splitSlots = slotCount == 6 && available < dp(528);
        slots.setBackgroundColor(0xff233831);
        slots.setOrientation(LinearLayout.VERTICAL);
        LinearLayout slotRow = null;
        for (int i = 0; i < slotCount; i++) {
            if (i == 0 || (splitSlots && i == 3)) {
                slotRow = new LinearLayout(getContext());
                slots.addView(slotRow);
            }
            final int slot = i;
            Button button = new Button(getContext());
            int id = snapshot[2+i];
            button.setAllCaps(false);
            button.setTextSize(13);
            button.setPadding(dp(2), dp(4), dp(2), dp(4));
            button.setMinHeight(dp(52));
            boolean eligible = canEquip && selected != 0 && (selected != 0x0c || slot >= 2 || snapshot[9] != 0);
            boolean flash = flashedSlot == slot;
            button.setTextColor(flash || eligible ? 0xff21342a : 0xfff8efd4);
            button.setBackgroundColor(flash ? 0xffb7f6b6 : eligible ? 0xffefd58c : 0xff364e42);
            button.setText(slotLabel(snapshot[SLOT_LABELS + slot]) + "\n" + (id == 0 ? "—" : name(id)));
            button.setEnabled(eligible && pendingTicket == 0);
            button.setOnClickListener(v -> {
                pendingItem = selected;
                pendingSlot = slot;
                pendingTicket = assign(snapshot[0], slot, selected);
                render();
            });
            LinearLayout.LayoutParams slotSize = new LinearLayout.LayoutParams(0, -2, 1);
            slotSize.setMargins(dp(1), dp(1), dp(1), dp(1));
            slotRow.addView(button, slotSize);
        }
    }

    private void stopTyping() {
        if (passwordField != null) passwordField.setText("");
        if (!editing) return;
        editing = false;
        InputMethodManager keyboard = getContext().getSystemService(InputMethodManager.class);
        keyboard.hideSoftInputFromWindow(getWindowToken(), 0);
        typing.editing(false);
    }

    private EditText accountField(String hint, boolean password) {
        EditText field = new EditText(getContext());
        field.setSingleLine();
        field.setHint(hint);
        field.setContentDescription(hint);
        field.setSaveEnabled(false);
        field.setInputType(InputType.TYPE_CLASS_TEXT | (password
                ? InputType.TYPE_TEXT_VARIATION_PASSWORD : InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS));
        field.setImeOptions((password ? EditorInfo.IME_ACTION_DONE : EditorInfo.IME_ACTION_NEXT)
                | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        field.setTextColor(textColor());
        field.setHintTextColor(textColor());
        field.setBackgroundTintList(ColorStateList.valueOf(textColor()));
        field.setMinHeight(dp(48));
        field.setPadding(0, dp(6), 0, dp(6));
        field.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        field.setOnTouchListener((view, event) -> {
            if (event.getActionMasked() == android.view.MotionEvent.ACTION_DOWN && !editing) {
                editing = true;
                typing.editing(true);
                field.requestFocus();
                field.post(() -> getContext().getSystemService(InputMethodManager.class)
                        .showSoftInput(field, InputMethodManager.SHOW_IMPLICIT));
            }
            return false;
        });
        awardRows.addView(field, new LinearLayout.LayoutParams(-1, -2));
        return field;
    }

    private void loginForm() {
        EditText username = accountField("Username", false);
        passwordField = accountField("Password", true);
        Button submit = new Button(getContext());
        submit.setText("Sign in");
        submit.setAllCaps(false);
        submit.setTypeface(menuFont);
        submit.setTextSize(22);
        submit.setTextColor(0xfff5efda);
        submit.setBackgroundColor(0xff233831);
        submit.setGravity(Gravity.CENTER);
        submit.setPadding(0, 0, 0, 0);
        submit.setOnClickListener(v -> {
            byte[] name = username.getText().toString().trim().getBytes(StandardCharsets.UTF_8);
            byte[] password = passwordField.getText().toString().getBytes(StandardCharsets.UTF_8);
            if (signIn(name, password)) {
                stopTyping();
                submit.setEnabled(false);
            } else {
                submit.setText("Check username and password");
            }
            java.util.Arrays.fill(password, (byte)0);
        });
        passwordField.setOnEditorActionListener((v, action, event) -> {
            if (action != EditorInfo.IME_ACTION_DONE) return false;
            submit.performClick();
            return true;
        });
        LinearLayout.LayoutParams action = new LinearLayout.LayoutParams(-1, dp(48));
        action.setMargins(0, dp(12), 0, dp(10));
        awardRows.addView(submit, action);
        TextView note = new TextView(getContext());
        note.setText("Casual mode. Using cheats pauses tracking until you leave the game.");
        note.setTextSize(14);
        note.setTextColor(textColor());
        awardRows.addView(note);
    }

    private void updateBadges() {
        int top = awardPage.getScrollY(), bottom = top + awardPage.getHeight();
        for (int i = 0; i < badgeViews.length; i++) {
            ImageView icon = badgeViews[i];
            if (icon.getDrawable() != null) continue;
            View row = (View) icon.getParent();
            if (row.getBottom() < top || row.getTop() > bottom) continue;
            int[] pixels = achievementBadge(awardRevision, i);
            if (pixels == null) continue;
            Bitmap bitmap = Bitmap.createBitmap(pixels, 64, 64, Bitmap.Config.ARGB_8888);
            BitmapDrawable drawable = new BitmapDrawable(getResources(), bitmap);
            drawable.setFilterBitmap(false);
            icon.setImageDrawable(drawable);
        }
    }

    private void renderAchievements() {
        String[] rows = achievements(awardRevision);
        if (rows == null) return;
        awardRevision = Integer.parseInt(rows[0]);
        int position = awardPage.getScrollY();
        stopTyping();
        passwordField = null;
        awardRows.removeAllViews();
        badgeViews = new ImageView[(rows.length - 3) / 4];
        if ("login".equals(rows[2])) {
            section(awardRows, "RetroAchievements");
            if (rows[1].startsWith("Sign-in failed")) {
                TextView error = new TextView(getContext());
                error.setText(rows[1]);
                error.setTextColor(textColor());
                awardRows.addView(error);
            }
            loginForm();
        } else {
            section(awardRows, rows[1]);
        }
        if ("retry".equals(rows[2])) {
            Button retry = new Button(getContext());
            retry.setText("Retry");
            retry.setOnClickListener(v -> retryAchievements());
            awardRows.addView(retry);
        }
        for (int i = 3; i < rows.length; i += 4) {
            LinearLayout row = new LinearLayout(getContext());
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setPadding(0, dp(14), 0, dp(12));
            ImageView icon = new ImageView(getContext());
            icon.setBackgroundColor((textColor() & 0xffffff) | 0x16000000);
            icon.setScaleType(ImageView.ScaleType.FIT_XY);
            badgeViews[(i - 3) / 4] = icon;
            LinearLayout.LayoutParams image = new LinearLayout.LayoutParams(dp(52), dp(52));
            image.setMarginEnd(dp(12));
            row.addView(icon, image);
            LinearLayout copy = new LinearLayout(getContext());
            copy.setOrientation(LinearLayout.VERTICAL);
            row.addView(copy, new LinearLayout.LayoutParams(0, -2, 1));
            awardRows.addView(row, new LinearLayout.LayoutParams(-1, -2));
            TextView title = new TextView(getContext());
            title.setText(rows[i]);
            title.setTextSize(23);
            title.setTypeface(menuFont);
            boolean earned = "1".equals(rows[i + 3]);
            title.setTextColor(earned ? 0xff19261f : 0xfff5efda);
            title.setBackgroundColor(earned ? 0xffefcf81 : 0xff304137);
            title.setPadding(dp(6), dp(1), dp(6), dp(2));
            copy.addView(title, new LinearLayout.LayoutParams(-1, -2));
            TextView detail = new TextView(getContext());
            detail.setText(rows[i + 1]);
            detail.setPadding(0, dp(4), 0, 0);
            detail.setTextSize(15);
            detail.setTextColor(textColor());
            copy.addView(detail);
            TextView progress = new TextView(getContext());
            progress.setText(rows[i + 2]);
            progress.setTextSize(14);
            progress.setTextColor(textColor());
            progress.setPadding(0, dp(5), 0, 0);
            copy.addView(progress);
            View divider = new View(getContext());
            divider.setBackgroundColor((textColor() & 0xffffff) | 0x33000000);
            awardRows.addView(divider, new LinearLayout.LayoutParams(-1, dp(1)));
        }
        awardPage.post(() -> awardPage.scrollTo(0, position));
    }

    private boolean tabVisible(int id) {
        return id >= INVENTORY && id <= ACHIEVEMENTS && (visibleTabs & (1 << id)) != 0;
    }

    private int firstTab() {
        for (int i = INVENTORY; i <= ACHIEVEMENTS; i++) if (tabVisible(i)) return i;
        return SETTINGS;
    }

    private int backgroundColor() { return theme == CUSTOM ? customColor : BACKGROUNDS[theme]; }

    private int textColor() {
        if (theme != CUSTOM) return theme == 0 ? 0xff25382d : 0xfff5efda;
        return Color.luminance(customColor) > 0.179f ? Color.BLACK : Color.WHITE;
    }

    private String hexColor() { return String.format(Locale.ROOT, "#%06X", customColor & 0xffffff); }

    private void addColorPicker(LinearLayout panel) {
        LinearLayout picker = new LinearLayout(getContext());
        picker.setOrientation(LinearLayout.VERTICAL);
        picker.setPadding(dp(10), dp(4), dp(10), 0);
        picker.setBackgroundColor(0xff233831);
        panel.addView(picker);
        TextView hex = new TextView(getContext());
        hex.setTextColor(Color.WHITE);
        hex.setTypeface(Typeface.MONOSPACE);
        hex.setGravity(Gravity.END);
        hex.setText(hexColor());
        picker.addView(hex);
        String[] channels = {"Red", "Green", "Blue"};
        int[] tints = {0xffff9791, 0xff9dde9b, 0xff9abaff};
        for (int i = 0; i < channels.length; i++) {
            final int shift = 16 - i * 8;
            LinearLayout row = new LinearLayout(getContext());
            row.setGravity(Gravity.CENTER_VERTICAL);
            picker.addView(row);
            TextView name = new TextView(getContext());
            name.setText(channels[i]);
            name.setTextColor(Color.WHITE);
            row.addView(name, new LinearLayout.LayoutParams(dp(52), -2));
            SeekBar slider = new SeekBar(getContext());
            slider.setContentDescription(channels[i]);
            slider.setMax(255);
            slider.setProgress((customColor >>> shift) & 255);
            ColorStateList tint = ColorStateList.valueOf(tints[i]);
            slider.setThumbTintList(tint);
            slider.setProgressTintList(tint);
            row.addView(slider, new LinearLayout.LayoutParams(0, dp(48), 1));
            slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                @Override public void onProgressChanged(SeekBar bar, int value, boolean fromUser) {
                    if (!fromUser) return;
                    customColor = (customColor & ~(255 << shift)) | (value << shift);
                    hex.setText(hexColor());
                    container.setBackgroundColor(customColor);
                    int ink = textColor();
                    for (int j = 0; j < panel.getChildCount(); j++) {
                        View child = panel.getChildAt(j);
                        if (child instanceof TextView) ((TextView)child).setTextColor(ink);
                    }
                    preferences.edit().putInt("customColor", customColor).apply();
                }
                @Override public void onStartTrackingTouch(SeekBar bar) {}
                @Override public void onStopTrackingTouch(SeekBar bar) {}
            });
        }
    }

    private void section(LinearLayout panel, String name) {
        TextView heading = new TextView(getContext());
        heading.setText(name);
        heading.setTextSize(26);
        heading.setIncludeFontPadding(false);
        heading.setGravity(Gravity.START);
        heading.setTypeface(menuFont);
        heading.setTextColor(textColor());
        heading.setPadding(0, dp(10), 0, dp(4));
        panel.addView(heading);
    }

    private void renderSettings() {
        settingsPage.removeAllViews();
        LinearLayout panel = new LinearLayout(getContext());
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(16), 0, dp(16), dp(16));
        settingsPage.addView(panel);
        section(panel, "Background");
        LinearLayout colors = new LinearLayout(getContext());
        panel.addView(colors);
        for (int i = 0; i < THEME_NAMES.length; i++) {
            final int choice = i;
            Button button = new Button(getContext());
            button.setAllCaps(false);
            button.setPadding(dp(2), 0, dp(2), 0);
            button.setText(THEME_NAMES[i]);
            styleTab(button, i == theme);
            button.setOnClickListener(v -> {
                theme = choice;
                preferences.edit().putInt("theme", theme).apply();
                render();
            });
            colors.addView(button, new LinearLayout.LayoutParams(0, dp(48), 1));
        }
        if (theme == CUSTOM) addColorPicker(panel);
        section(panel, "Visible tabs");
        for (int i = INVENTORY; i <= ACHIEVEMENTS; i++) {
            final int id = i, bit = 1 << i;
            Switch toggle = new Switch(getContext());
            toggle.setText(i == GUIDE ? "Walkthrough" : TAB_NAMES[i]);
            toggle.setTextSize(16);
            toggle.setTextColor(textColor());
            toggle.setChecked(tabVisible(i));
            toggle.setMinHeight(dp(48));
            toggle.setOnCheckedChangeListener((v, on) -> {
                visibleTabs = on ? visibleTabs | bit : visibleTabs & ~bit;
                preferences.edit().putInt("visibleTabs", visibleTabs & 7)
                        .putBoolean("showAwards", tabVisible(ACHIEVEMENTS)).apply();
                tabButtons[id].setVisibility(on ? View.VISIBLE : View.GONE);
            });
            panel.addView(toggle);
        }
    }


    private void renderGuide() {
        currentGuideGame = guideGame();
        if (currentGuideGame != 0) manualGuide = 0;
        int edition = currentGuideGame == 0 ? manualGuide : currentGuideGame;
        if (edition == 0) {
            showLibrary();
            return;
        }
        if (guide == null) {
            guide = new WalkthroughView(getContext());
            guide.setStatusColor(textColor());
            container.addView(guide, new LinearLayout.LayoutParams(-1, 0, 1));
        }
        page.setVisibility(View.GONE);
        guide.setVisibility(View.VISIBLE);
        library.setVisibility(View.GONE);
        libraryBack.setVisibility(currentGuideGame == 0 ? View.VISIBLE : View.GONE);
        guide.setGame(edition == 1 ? "ages" : "seasons");
    }

    private void renderMap() {
        int plane = mapSnapshot == null ? -2 : mapSnapshot[MAP_PLANE];
        if (plane < 0) {
            previousDungeon = -1;
            mapImage.resetViewport();
            showLibrary();
            return;
        }
        library.setVisibility(View.GONE);
        page.setVisibility(View.VISIBLE);
        mapImage.setVisibility(View.VISIBLE);
        boolean dungeon = plane == 2;
        floorButtons.removeAllViews();
        floorButtons.setVisibility(View.GONE);
        if (!dungeon) previousDungeon = -1;
        if (dungeon && mapSnapshot[MAP_VISIBLE] == 0) {
            mapImage.setImageDrawable(null);
            mapImage.setContentDescription(null);
            mapImage.resetViewport();
            page.setText("No mapped floors yet");
            return;
        }

        boolean seasons = mapSnapshot[MAP_GAME] != 0;
        int width = mapSnapshot[MAP_WIDTH], height = mapSnapshot[MAP_HEIGHT];
        int room = mapSnapshot[MAP_ROOM], columns = dungeon ? 8 : 16;
        int offset = MAP_PIXELS;
        boolean showLink = true;
        int area = (seasons ? 256 : 0) + (dungeon ? 2 + mapSnapshot[MAP_DUNGEON] : plane);
        if (dungeon) {
            int linkFloor = mapSnapshot[MAP_LINK_FLOOR], visible = mapSnapshot[MAP_VISIBLE];
            if (area != previousDungeon || linkFloor != previousLinkFloor || (visible & (1 << selectedFloor)) == 0) {
                selectedFloor = linkFloor < 8 && (visible & (1 << linkFloor)) != 0
                        ? linkFloor : Integer.numberOfTrailingZeros(visible);
            }
            previousDungeon = area;
            previousLinkFloor = linkFloor;
            int base = mapSnapshot[MAP_BASE_FLOOR];
            for (int i = 0; i < mapSnapshot[MAP_FLOORS]; i++) {
                if ((visible & (1 << i)) == 0) continue;
                final int floor = i;
                Button button = new Button(getContext());
                String label = floorName(base + i);
                button.setText(i == linkFloor ? "◆ " + label : label);
                button.setPadding(0, 0, 0, 0);
                button.setContentDescription(label + (i == linkFloor ? ", Link’s floor" : ""));
                styleTab(button, i == selectedFloor);
                button.setOnClickListener(v -> { selectedFloor = floor; renderMap(); });
                floorButtons.addView(button, new LinearLayout.LayoutParams(0, -2, 1));
            }
            if (floorButtons.getChildCount() > 1) floorButtons.setVisibility(View.VISIBLE);
            offset += width * height * selectedFloor;
            showLink = selectedFloor == linkFloor;
            page.setText(dungeonName(seasons, mapSnapshot[MAP_DUNGEON]) + " · " + floorName(base + selectedFloor));
        } else {
            page.setText(seasons ? (plane == 0 ? "Holodrum" : "Subrosia")
                    : (plane == 0 ? "Labrynna · Present" : "Labrynna · Past"));
        }
        mapImage.setArea(area * 8 + (dungeon ? selectedFloor : 0));
        Bitmap image = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        image.setPixels(mapSnapshot, offset, width, 0, 0, width, height);
        int cx = (room % columns) * 8 + 3, cy = (room / columns) * 8 + 3;
        if (showLink && cx < width && cy < height) {
            for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) {
                int distance = Math.abs(x) + Math.abs(y);
                if (distance <= 3) image.setPixel(cx+x, cy+y, distance == 3 ? 0xff26332c : 0xffffdf55);
            }
        }
        BitmapDrawable art = new BitmapDrawable(getContext().getResources(), image);
        art.setFilterBitmap(false);
        mapImage.setImageDrawable(art);
        mapImage.setContentDescription(page.getText() + (showLink && cx < width && cy < height
                ? ", Link at column " + (room % columns + 1) + ", row " + (room / columns + 1) : ""));
    }

    private static String floorName(int index) {
        return index < 3 ? "B" + (3 - index) : (index - 2) + "F";
    }

    private static final String[] AGES_DUNGEONS = {"", "Spirit’s Grave", "Wing Dungeon",
            "Moonlit Grotto", "Skull Dungeon", "Crown Dungeon", "Mermaid’s Cave",
            "Jabu-Jabu’s Belly", "Ancient Tomb"};
    private static final String[] SEASONS_DUNGEONS = {"", "Gnarled Root Dungeon", "Snake’s Remains",
            "Poison Moth’s Lair", "Dancing Dragon Dungeon", "Unicorn’s Cave", "Ancient Ruins",
            "Explorer’s Crypt", "Sword & Shield Maze"};

    private static String dungeonName(boolean seasons, int index) {
        if (!seasons && index == 12) return "Mermaid’s Cave · Past";
        if (!seasons && index == 6) return "Mermaid’s Cave · Present";
        if (index < 1 || index > 8) return "Dungeon";
        return (seasons ? SEASONS_DUNGEONS : AGES_DUNGEONS)[index];
    }

    private String name(int id) {
        int level = 0;
        for (int pos = HEADER; pos < snapshot.length; pos += RECORD) {
            if (snapshot[pos] == id) { level = snapshot[pos + 258]; break; }
        }
        if (id == 1 && level == 3) return "Mirror Shield";
        if (id == 1 && level == 2) return "Iron Shield";
        if (id == 5 && level == 3) return "Master Sword";
        if (id == 5 && level == 2) return "Noble Sword";
        if (id == 6 && level == 2) return "Magical Boomerang";
        if (id == 10 && level == 2) return "Long Hook";
        if (id == 14 && level >= 1 && level <= 3)
            return new String[]{"", "Ricky’s Flute", "Dimitri’s Flute", "Moosh’s Flute"}[level];
        if (id == 19 && level == 2) return "Hyper Slingshot";
        if (id == 22 && level == 2) return "Power Glove";
        if (id == 23 && level == 2) return "Roc’s Cape";
        if (id == 30) return "Fool’s Ore";
        if (id < NAMES.length && !NAMES[id].isEmpty()) return NAMES[id];
        return "Item " + id;
    }

    private static void styleTab(Button button, boolean selected) {
        button.setSelected(selected);
        button.setBackgroundColor(selected ? 0xffefd58c : 0xff364e42);
        button.setTextColor(selected ? 0xff25382d : 0xffe4dcba);
    }
}
