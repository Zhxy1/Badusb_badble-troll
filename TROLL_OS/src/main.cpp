
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <Wire.h>
#include <SD.h>
#include <Preferences.h>
#include <RotaryEncoder.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <vector>

static constexpr int PIN_ENC_A = 4;
static constexpr int PIN_ENC_B = 5;
static constexpr int PIN_SELECT = 0;
static constexpr int PIN_BACK = 6;
static constexpr int PIN_SD_CS = 13;
static constexpr int PIN_SD_SCK = 11;
static constexpr int PIN_SD_MISO = 10;
static constexpr int PIN_SD_MOSI = 9;
static constexpr int PIN_POWER_ENABLE = 15;
static constexpr int PIN_I2C_SDA = 8;
static constexpr int PIN_I2C_SCL = 18;
static constexpr int PIN_BACKLIGHT = 21;
static constexpr uint32_t LOG_LIMIT = 12000;

TFT_eSPI tft;
SPIClass sdSPI(FSPI);
RotaryEncoder encoder(PIN_ENC_A, PIN_ENC_B, RotaryEncoder::LatchMode::TWO03);
Preferences prefs;

struct Theme {
  uint16_t bg, fg, accent, muted, warn;
  const char* name;
};

Theme themes[] = {
  {0x0000, 0x07E0, 0x07E0, 0x03A0, 0xFD20, "DARK TERMINAL"},
  {0x1008, 0xF81F, 0x07FF, 0x7BEF, 0xFD20, "CYBER NEON"},
  {0xFFFF, 0x0000, 0x001F, 0x7BEF, 0xF800, "MINIMAL"},
  {0x2104, 0xFFE0, 0xF800, 0x8410, 0xFD20, "RETRO"}
};

const uint16_t accents[] = {0x07E0, 0xF800, 0x001F, 0x801F};
const char* accentNames[] = {"GREEN", "RED", "BLUE", "PURPLE"};

uint8_t themeIndex = 0, accentIndex = 0, brightness = 220;
Theme theme;

String currentFolder = "/TROLL";
String selectedPath;
String pinCode;

bool advancedUnlocked = false;
bool sdReady = false;
bool bleStarted = false;

int menuIndex = 0;
int previousEncoder = 0;

String statusLine = "READY";

const char* mainItems[] = {
  "USB PLAYGROUND",
  "BLE PLAYGROUND",
  "ACTIVITY LOG",
  "CARD MANAGER",
  "SETTINGS"
};

constexpr int MAIN_COUNT = 5;

void applyTheme() {
  theme = themes[themeIndex];
  theme.accent = accents[accentIndex];
}

void waitRelease() {
  while (digitalRead(PIN_SELECT) == LOW ||
         digitalRead(PIN_BACK) == LOW) {
    delay(10);
  }
  delay(100);
}

bool clicked() {
  return digitalRead(PIN_SELECT) == LOW;
}

bool backed() {
  return digitalRead(PIN_BACK) == LOW;
}

int readWheel(int current, int minValue, int maxValue) {
  encoder.tick();

  int p = encoder.getPosition();

  if (p != previousEncoder) {
    current += (p > previousEncoder) ? 1 : -1;
    previousEncoder = p;

    if (current < minValue) current = maxValue;
    if (current > maxValue) current = minValue;
  }

  return current;
}

void logEvent(const String& action, const String& result) {
  if (!sdReady) return;

  if (!SD.exists("/TROLL_OS")) SD.mkdir("/TROLL_OS");
  if (!SD.exists("/TROLL_OS/Logs")) SD.mkdir("/TROLL_OS/Logs");

  const char* path = "/TROLL_OS/Logs/activity.txt";

  File old = SD.open(path, FILE_READ);

  if (old && old.size() > LOG_LIMIT) {
    old.close();

    SD.remove("/TROLL_OS/Logs/activity.old.txt");
    SD.rename(path, "/TROLL_OS/Logs/activity.old.txt");
  } else if (old) {
    old.close();
  }

  File f = SD.open(path, FILE_APPEND);

  if (!f) return;

  f.printf(
    "uptime_ms=%lu | %s | %s\n",
    (unsigned long)millis(),
    action.c_str(),
    result.c_str()
  );

  f.close();
}

void drawHeader(const String& title) {
  tft.fillScreen(theme.bg);

  tft.fillRect(0, 0, tft.width(), 24, theme.accent);

  tft.setTextColor(theme.bg, theme.accent);
  tft.setTextFont(2);
  tft.drawString("TROLL OS", 5, 4);

  tft.setTextFont(1);

  // FIXED: Added required font argument.
  tft.drawRightString(title, tft.width() - 5, 8, 1);
}

void drawFooter() {
  int h = tft.height();

  tft.drawFastHLine(0, h - 23, tft.width(), theme.muted);

  tft.setTextColor(theme.muted, theme.bg);
  tft.setTextFont(1);

  tft.drawString("WHEEL: MOVE  CLICK: SELECT", 5, h - 18);
  tft.drawString("BACK: RETURN", 5, h - 9);
}

void showMessage(const String& title, const String& body) {
  drawHeader(title);

  tft.setTextColor(theme.fg, theme.bg);
  tft.setTextFont(2);

  int y = 42;
  int start = 0;

  while (start < (int)body.length() && y < tft.height() - 45) {
    int end = body.indexOf('\n', start);

    if (end < 0) end = body.length();

    String line = body.substring(start, end);

    while (line.length() > 25) {
      tft.drawString(line.substring(0, 25), 7, y);
      y += 20;
      line.remove(0, 25);
    }

    if (line.length()) {
      tft.drawString(line, 7, y);
      y += 20;
    }

    start = end + 1;
  }

  tft.setTextFont(1);
  tft.setTextColor(theme.muted, theme.bg);

  tft.drawString(
    "CLICK OR BACK TO RETURN",
    7,
    tft.height() - 35
  );

  while (!clicked() && !backed()) delay(20);

  waitRelease();
}

bool enterPin(const String& title, String& entered) {
  entered = "";
  int digit = 0;

  while (entered.length() < 4) {
    drawHeader(title);

    tft.setTextColor(theme.fg, theme.bg);
    tft.setTextFont(2);

    tft.drawString("ENTER 4-DIGIT PIN", 7, 45);

    tft.setTextFont(4);

    String shown = entered;

    for (int i = 0; i < 4; ++i) {
      shown += (i < (int)entered.length())
        ? " *"
        : (i == (int)entered.length()
          ? " " + String(digit)
          : " _");
    }

    tft.drawString(shown, 7, 90);

    tft.setTextFont(1);

    tft.drawString("WHEEL: CHANGE DIGIT", 7, 155);
    tft.drawString("CLICK: CONFIRM DIGIT", 7, 171);
    tft.drawString("BACK: CANCEL", 7, 187);

    while (true) {
      encoder.tick();

      int p = encoder.getPosition();

      if (p != previousEncoder) {
        digit = (digit + ((p > previousEncoder) ? 1 : 9)) % 10;
        previousEncoder = p;
        break;
      }

      if (clicked()) {
        waitRelease();
        entered += String(digit);
        break;
      }

      if (backed()) {
        waitRelease();
        return false;
      }

      delay(15);
    }
  }

  return true;
}

bool advancedGate() {
  if (advancedUnlocked) return true;

  String attempt;

  if (!enterPin("ADVANCED MODE", attempt)) return false;

  if (attempt == pinCode) {
    advancedUnlocked = true;

    logEvent("Advanced Mode", "unlocked");

    showMessage(
      "ADVANCED MODE",
      "UNLOCKED\nSession access enabled"
    );

    return true;
  }

  logEvent("Advanced Mode", "incorrect PIN");

  showMessage("ACCESS DENIED", "INCORRECT PIN");

  return false;
}

void setupFirstPin() {
  pinCode = prefs.getString("pin", "");

  if (pinCode.length() == 4) return;

  String first, second;

  showMessage(
    "FIRST START",
    "Create a 4-digit PIN\nfor Advanced Mode."
  );

  while (true) {
    if (!enterPin("SET NEW PIN", first)) continue;
    if (!enterPin("CONFIRM PIN", second)) continue;

    if (first == second) break;

    showMessage("PIN MISMATCH", "Please try again.");
  }

  pinCode = first;

  prefs.putString("pin", pinCode);
}

int chooseMenu(
  const String& title,
  const std::vector<String>& items,
  int selected = 0
) {
  if (items.empty()) return -1;

  selected = constrain(
    selected,
    0,
    (int)items.size() - 1
  );

  while (true) {
    drawHeader(title);

    tft.setTextFont(1);

    int rows = (tft.height() - 55) / 22;
    int first = max(0, selected - rows + 1);

    for (
      int i = first;
      i < (int)items.size() && i < first + rows;
      ++i
    ) {
      int y = 31 + (i - first) * 22;

      if (i == selected) {
        tft.fillRoundRect(
          3, y - 2, tft.width() - 6, 19, 3,
          theme.accent
        );

        tft.setTextColor(theme.bg, theme.accent);
      } else {
        tft.setTextColor(theme.fg, theme.bg);
      }

      String line = items[i];

      if (line.length() > 37) {
        line = line.substring(0, 37);
      }

      tft.drawString(
        (i == selected ? "> " : "  ") + line,
        7,
        y + 2
      );
    }

    drawFooter();

    selected = readWheel(
      selected,
      0,
      items.size() - 1
    );

    if (clicked()) {
      waitRelease();
      return selected;
    }

    if (backed()) {
      waitRelease();
      return -1;
    }

    delay(15);
  }
}

bool confirmAction(
  const String& title,
  const String& question
) {
  int c = chooseMenu(
    title,
    {"CANCEL", "CONFIRM: " + question}
  );

  return c == 1;
}

String readTextInput(
  const String& title,
  const String& initial = ""
) {
  const String alphabet =
    " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";

  String value = initial;
  int pos = 0;

  while (true) {
    drawHeader(title);

    tft.setTextColor(theme.fg, theme.bg);
    tft.setTextFont(2);

    tft.drawString("NAME:", 7, 43);
    tft.drawString(value + "_", 7, 70);

    tft.setTextFont(1);

    tft.drawString("WHEEL: CHARACTER", 7, 125);
    tft.drawString("CLICK: ADD / NEXT", 7, 141);
    tft.drawString("BACK: DELETE / FINISH", 7, 157);
    tft.drawString("HOLD BACK NOT REQUIRED", 7, 173);

    pos = readWheel(
      pos,
      0,
      alphabet.length() - 1
    );

    tft.drawString(
      String("CHAR: ") + alphabet[pos],
      7,
      205
    );

    if (clicked()) {
      waitRelease();

      if (alphabet[pos] == ' ') {
        if (value.length()) return value;
      } else if (value.length() < 20) {
        value += alphabet[pos];
      }
    }

    if (backed()) {
      waitRelease();

      if (value.length()) {
        value.remove(value.length() - 1);
      } else {
        return "";
      }
    }

    delay(15);
  }
}

std::vector<String> listEntries(const String& path) {
  std::vector<String> entries;

  File dir = SD.open(path);

  if (!dir || !dir.isDirectory()) return entries;

  File f = dir.openNextFile();

  while (f) {
    String name = String(f.name());

    int slash = name.lastIndexOf('/');

    if (slash >= 0) {
      name = name.substring(slash + 1);
    }

    if (f.isDirectory()) {
      name = "> " + name;
    }

    entries.push_back(name);

    f.close();

    f = dir.openNextFile();
  }

  dir.close();

  return entries;
}

String childPath(
  const String& folder,
  const String& name
) {
  return (
    folder.endsWith("/")
      ? folder
      : folder + "/"
  ) + name;
}

void showFileInfo(const String& path) {
  File f = SD.open(path, FILE_READ);

  if (!f) {
    showMessage("FILE INFO", "Could not open file.");
    return;
  }

  String body =
    "NAME: " +
    path.substring(path.lastIndexOf('/') + 1) +
    "\nSIZE: " +
    String((unsigned long)f.size()) +
    " bytes\nTYPE: " +
    (f.isDirectory() ? "FOLDER" : "FILE") +
    "\n\nDATE: not available\nMODIFIED: not available";

  f.close();

  showMessage("FILE INFO", body);
}

void browseFolder(String path, bool demoMode) {
  if (!sdReady) {
    showMessage(
      "SD CARD",
      "CARD NOT FOUND\nCheck FAT32 card and reboot."
    );
    return;
  }

  if (!SD.exists(path)) SD.mkdir(path);

  currentFolder = path;

  prefs.putString("lastfolder", currentFolder);

  int index = 0;

  while (true) {
    std::vector<String> entries = listEntries(currentFolder);

    std::vector<String> display = {
      "..  [UP ONE LEVEL]"
    };

    for (auto &e : entries) {
      display.push_back(e);
    }

    int choice = chooseMenu(
      demoMode ? "SELECT DEMO FILE" : "SD BROWSER",
      display,
      index
    );

    if (choice < 0) return;

    index = choice;

    if (choice == 0) {
      if (currentFolder != "/") {
        int slash = currentFolder.lastIndexOf('/');

        currentFolder =
          slash <= 0
            ? "/"
            : currentFolder.substring(0, slash);

        prefs.putString("lastfolder", currentFolder);
      }

      index = 0;
      continue;
    }

    String entry = entries[choice - 1];

    bool isDir = entry.startsWith("> ");

    String clean = isDir
      ? entry.substring(2)
      : entry;

    String full = childPath(currentFolder, clean);

    if (isDir) {
      currentFolder = full;

      prefs.putString("lastfolder", currentFolder);

      index = 0;
      continue;
    }

    selectedPath = full;

    if (demoMode) {
      File f = SD.open(full, FILE_READ);

      size_t size = f ? f.size() : 0;

      String preview =
        "FILE: " + clean +
        "\nSIZE: " + String((unsigned long)size) +
        " bytes\n\nScripts are not executed.\nThis build only previews files.";

      if (f) f.close();

      showMessage("DEMO DETAILS", preview);

      logEvent("USB file selected", clean);
    } else {
      showFileInfo(full);
    }
  }
}

void showUsbPlayground() {
  int c = chooseMenu(
    "USB PLAYGROUND",
    {
      "SAFE TERMINAL DEMO",
      "BROWSE TROLL FILES",
      "BACK"
    }
  );

  if (c == 0) {
    showMessage(
      "SAFE USB DEMO",
      "SIMULATED TERMINAL\n\n"
      "  /\\_/\\\\\n"
      " ( o.o )\n"
      "  > ^ <\n\n"
      "Demo is on-device only.\n"
      "No host keystrokes sent."
    );

    logEvent(
      "USB demo",
      "on-device simulation shown"
    );
  } else if (c == 1) {
    browseFolder("/TROLL", true);
  }
}

void showBlePlayground() {
  if (!advancedGate()) return;

  drawHeader("BLE SCAN");

  tft.setTextColor(theme.fg, theme.bg);
  tft.setTextFont(2);

  tft.drawString("PASSIVE SCAN...", 7, 55);

  tft.setTextFont(1);

  tft.drawString(
    "Nearby advertisers only",
    7,
    82
  );

  if (!bleStarted) {
    BLEDevice::init("TROLL_OS");
    bleStarted = true;
  }

  BLEScan* scan = BLEDevice::getScan();

  scan->setActiveScan(false);
  scan->setInterval(100);
  scan->setWindow(80);

  // FIXED: scan->start returns a value, not a pointer.
  BLEScanResults results = scan->start(5, false);

  int count = results.getCount();

  drawHeader("BLE RESULTS");

  tft.setTextColor(theme.fg, theme.bg);
  tft.setTextFont(1);

  tft.drawString(
    "FOUND: " + String(count),
    7,
    32
  );

  int shown = min(count, 9);

  for (int i = 0; i < shown; ++i) {
    BLEAdvertisedDevice d = results.getDevice(i);

    // FIXED: Convert the standard string to Arduino String.
    String name = d.haveName()
      ? String(d.getName().c_str())
      : String("(unnamed)");

    if (name.length() > 17) {
      name = name.substring(0, 17);
    }

    tft.drawString(
      name,
      7,
      52 + i * 21
    );

    // FIXED: Added required font argument.
    tft.drawRightString(
      String(d.getRSSI()) + " dBm",
      tft.width() - 6,
      52 + i * 21,
      1
    );
  }

  scan->clearResults();

  logEvent(
    "BLE scan",
    String(count) + " advertisers discovered"
  );

  tft.setTextColor(theme.muted, theme.bg);

  tft.drawString(
    "CLICK/BACK TO RETURN",
    7,
    tft.height() - 35
  );

  while (!clicked() && !backed()) {
    delay(20);
  }

  waitRelease();
}

void showActivityLog() {
  if (
    !sdReady ||
    !SD.exists("/TROLL_OS/Logs/activity.txt")
  ) {
    showMessage(
      "ACTIVITY LOG",
      "NO LOG ENTRIES YET"
    );
    return;
  }

  File f = SD.open(
    "/TROLL_OS/Logs/activity.txt",
    FILE_READ
  );

  String contents;

  if (f) {
    size_t size = f.size();

    if (size > 1000) {
      f.seek(size - 1000);
    }

    while (f.available() && contents.length() < 950) {
      contents += (char)f.read();
    }

    f.close();
  }

  showMessage(
    "ACTIVITY LOG",
    contents.length() ? contents : "EMPTY"
  );

  int c = chooseMenu(
    "LOG OPTIONS",
    {
      "EXPORT COPY",
      "CLEAR LOG",
      "BACK"
    }
  );

  if (c == 0 && sdReady) {
    File src = SD.open(
      "/TROLL_OS/Logs/activity.txt",
      FILE_READ
    );

    File dst = SD.open(
      "/TROLL_OS/Logs/activity_export.txt",
      FILE_WRITE
    );

    if (src && dst) {
      while (src.available()) {
        dst.write(src.read());
      }
    }

    if (src) src.close();
    if (dst) dst.close();

    showMessage(
      "LOG EXPORT",
      "Saved activity_export.txt"
    );
  } else if (
    c == 1 &&
    confirmAction("CLEAR LOG?", "DELETE LOG")
  ) {
    SD.remove("/TROLL_OS/Logs/activity.txt");

    logEvent("Activity log", "cleared");

    showMessage("ACTIVITY LOG", "LOG CLEARED");
  }
}

void cardManager() {
  if (!sdReady) {
    showMessage(
      "CARD MANAGER",
      "SD CARD NOT FOUND"
    );
    return;
  }

  while (true) {
    uint64_t total = SD.totalBytes();
    uint64_t used = SD.usedBytes();

    String storage =
      "USED: " +
      String((unsigned long)(used / 1024)) +
      " KB\nTOTAL: " +
      String((unsigned long)(total / 1024)) +
      " KB\nFREE: " +
      String((unsigned long)((total - used) / 1024)) +
      " KB";

    int c = chooseMenu(
      "CARD MANAGER",
      {
        "BROWSE SD",
        "SEARCH FILES",
        "CREATE FOLDER",
        "STORAGE INFO",
        "BACK"
      }
    );

    if (c < 0 || c == 4) return;

    if (c == 0) {
      browseFolder("/", false);
    } else if (c == 1) {
      String query = readTextInput("SEARCH NAME");

      if (!query.length()) continue;

      std::vector<String> hits;
      std::vector<String> stack = {"/"};

      while (stack.size() && hits.size() < 30) {
        String folder = stack.back();

        stack.pop_back();

        for (auto &e : listEntries(folder)) {
          bool dir = e.startsWith("> ");

          String n = dir
            ? e.substring(2)
            : e;

          String p = childPath(folder, n);

          if (n.indexOf(query) >= 0) {
            hits.push_back(p);
          }

          if (dir && stack.size() < 40) {
            stack.push_back(p);
          }
        }
      }

      if (!hits.size()) {
        showMessage("SEARCH", "NO MATCHES");
      } else {
        int h = chooseMenu("SEARCH RESULTS", hits);

        if (h >= 0) {
          showFileInfo(hits[h]);
        }
      }
    } else if (c == 2) {
      String name = readTextInput("NEW FOLDER NAME");

      if (name.length()) {
        String p = childPath(currentFolder, name);

        bool ok = SD.mkdir(p);

        showMessage(
          "CREATE FOLDER",
          ok ? "FOLDER CREATED" : "CREATE FAILED"
        );

        logEvent("Create folder", name);
      }
    } else if (c == 3) {
      showMessage("STORAGE", storage);
    }
  }
}

void changeBrightness() {
  int value = brightness;

  while (true) {
    drawHeader("BRIGHTNESS");

    tft.setTextColor(theme.fg, theme.bg);
    tft.setTextFont(2);

    tft.drawString(
      "LEVEL: " + String(value * 100 / 255) + "%",
      7,
      65
    );

    tft.drawRect(
      7,
      105,
      tft.width() - 14,
      15,
      theme.fg
    );

    tft.fillRect(
      9,
      107,
      (tft.width() - 18) * value / 255,
      11,
      theme.accent
    );

    tft.setTextFont(1);

    tft.drawString("WHEEL: ADJUST", 7, 150);
    tft.drawString("CLICK: SAVE  BACK: CANCEL", 7, 166);

    value = constrain(
      value +
      (
        (encoder.getPosition() != previousEncoder)
          ? (
              (encoder.getPosition() > previousEncoder)
                ? 5
                : -5
            )
          : 0
      ),
      5,
      255
    );

    previousEncoder = encoder.getPosition();

    analogWrite(PIN_BACKLIGHT, value);

    if (clicked()) {
      waitRelease();

      brightness = value;

      prefs.putUChar("bright", brightness);

      return;
    }

    if (backed()) {
      waitRelease();

      analogWrite(PIN_BACKLIGHT, brightness);

      return;
    }

    encoder.tick();

    delay(15);
  }
}

void showSettings() {
  while (true) {
    int c = chooseMenu(
      "SETTINGS",
      {
        "CHANGE THEME",
        "CHANGE ACCENT",
        "ADVANCED MODE",
        "LOCK ADVANCED MODE",
        "CHANGE PIN",
        "BRIGHTNESS",
        "BACK"
      }
    );

    if (c < 0 || c == 6) return;

    if (c == 0) {
      themeIndex = (themeIndex + 1) % 4;

      prefs.putUChar("theme", themeIndex);

      applyTheme();
    } else if (c == 1) {
      accentIndex = (accentIndex + 1) % 4;

      prefs.putUChar("accent", accentIndex);

      applyTheme();
    } else if (c == 2) {
      advancedGate();
    } else if (c == 3) {
      advancedUnlocked = false;

      logEvent("Advanced Mode", "locked");

      showMessage("ADVANCED MODE", "LOCKED");
    } else if (c == 4 && advancedGate()) {
      String a, b;

      if (
        enterPin("NEW PIN", a) &&
        enterPin("CONFIRM PIN", b) &&
        a == b
      ) {
        pinCode = a;

        prefs.putString("pin", pinCode);

        showMessage("PIN UPDATED", "NEW PIN SAVED");
      } else {
        showMessage(
          "PIN UPDATE",
          "CANCELLED OR MISMATCH"
        );
      }
    } else if (c == 5) {
      changeBrightness();
    }
  }
}

void drawMain() {
  drawHeader("MAIN MENU");

  tft.setTextColor(theme.fg, theme.bg);
  tft.setTextFont(1);

  tft.drawString("SYSTEM: ONLINE", 7, 32);

  tft.drawString(
    String("SD: ") + (sdReady ? "READY" : "NOT FOUND"),
    7,
    45
  );

  for (int i = 0; i < MAIN_COUNT; ++i) {
    int y = 73 + i * 34;

    if (i == menuIndex) {
      tft.fillRoundRect(
        4,
        y - 2,
        tft.width() - 8,
        27,
        4,
        theme.accent
      );

      tft.setTextColor(theme.bg, theme.accent);
    } else {
      tft.setTextColor(theme.fg, theme.bg);
    }

    tft.drawString(
      String(i == menuIndex ? "> " : "  ") + mainItems[i],
      10,
      y + 5
    );
  }

  drawFooter();
}

void setup() {
  pinMode(PIN_POWER_ENABLE, OUTPUT);

  digitalWrite(PIN_POWER_ENABLE, HIGH);

  pinMode(PIN_BACKLIGHT, OUTPUT);
  pinMode(PIN_SELECT, INPUT_PULLUP);
  pinMode(PIN_BACK, INPUT_PULLUP);

  analogWrite(PIN_BACKLIGHT, brightness);

  Serial.begin(115200);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  tft.init();
  tft.setRotation(0);
  tft.setTextWrap(false);

  prefs.begin("trollos", false);

  themeIndex = prefs.getUChar("theme", 0) % 4;
  accentIndex = prefs.getUChar("accent", 0) % 4;

  brightness = prefs.getUChar("bright", 220);

  analogWrite(PIN_BACKLIGHT, brightness);

  applyTheme();

  sdSPI.begin(
    PIN_SD_SCK,
    PIN_SD_MISO,
    PIN_SD_MOSI,
    PIN_SD_CS
  );

  sdReady = SD.begin(
    PIN_SD_CS,
    sdSPI,
    20000000
  );

  if (sdReady) {
    if (!SD.exists("/TROLL")) SD.mkdir("/TROLL");
    if (!SD.exists("/TROLL_OS")) SD.mkdir("/TROLL_OS");

    if (!SD.exists("/TROLL_OS/Logs")) {
      SD.mkdir("/TROLL_OS/Logs");
    }
  }

  currentFolder = prefs.getString(
    "lastfolder",
    "/TROLL"
  );

  if (sdReady && !SD.exists(currentFolder)) {
    currentFolder = "/TROLL";
  }

  setupFirstPin();

  logEvent("Boot", "TROLL OS started");

  previousEncoder = encoder.getPosition();
}

void loop() {
  drawMain();

  while (true) {
    menuIndex = readWheel(
      menuIndex,
      0,
      MAIN_COUNT - 1
    );

    if (clicked()) {
      waitRelease();

      switch (menuIndex) {
        case 0:
          showUsbPlayground();
          break;

        case 1:
          showBlePlayground();
          break;

        case 2:
          showActivityLog();
          break;

        case 3:
          cardManager();
          break;

        case 4:
          showSettings();
          break;
      }

      drawMain();
    }

    if (backed()) {
      waitRelease();

      advancedUnlocked = false;

      showMessage(
        "TROLL OS",
        "Advanced Mode locked\nfor this session."
      );

      drawMain();
    }

    delay(15);
  }
}
