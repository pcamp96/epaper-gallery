#include "epd7in3f_stream.h"
#include "secrets.h"
#include "splash.h" // Uncomment this after generating splash.h
#include <Arduino_JSON.h>
#include <WiFiS3.h>

// Check if splash.h exists (this is a hack, user must uncomment above)
#ifdef SPLASH_H
#define HAS_LOCAL_SPLASH true
#else
#define HAS_LOCAL_SPLASH false
#endif

// --- Configuration ---
// How long to sleep between updates (in seconds)
// 3600 = 1 hour
// 2700 = 45 minutes
// 1800 = 30 minutes
// 900 = 15 minutes
// 600 = 10 minutes
// 300 = 5 minutes
// 90 = 1.5 minutes
// 60   = 1 minute (for testing)
const unsigned long SLEEP_SECONDS = 600;

// Smart Shuffle History
const int HISTORY_SIZE = 10;
int history[HISTORY_SIZE];
int historyIndex = 0;

WiFiClient client;
EpdStream epd;

void setup() {
  Serial.begin(115200);
  // while (!Serial) delay(10);

  // Seed random number generator with noise from unconnected pin A0
  randomSeed(analogRead(A0));

  // Initialize history with -1
  for (int i = 0; i < HISTORY_SIZE; i++) {
    history[i] = -1;
  }

  Serial.println("Initializing E-Ink Display...");
  if (epd.Init() != 0) {
    Serial.println("e-Paper init failed");
    return;
  }
  Serial.println("e-Paper init done");

  // --- Splash Screen Logic ---

#ifdef SPLASH_H
  Serial.println("Displaying local splash screen...");
  epd.DisplayFromProgmem(splash_data);
#endif

  // Connect to WiFi (Always needed for loop)
  Serial.print("Connecting to ");
  Serial.println(ssid);

  int status = WL_IDLE_STATUS;
  status = WiFi.begin(ssid, pass);

  unsigned long startAttemptTime = millis();

  // Wait for connection with timeout (10 seconds)
  while (status != WL_CONNECTED && millis() - startAttemptTime < 10000) {
    Serial.print(".");
    delay(500);
    status = WiFi.status();
  }
  Serial.println();

  if (status == WL_CONNECTED) {
    Serial.println("WiFi connected");
    // Wait for IP
    Serial.print("Waiting for IP...");
    while (WiFi.localIP() == IPAddress(0, 0, 0, 0)) {
      Serial.print(".");
      delay(500);
    }
    Serial.println();
    Serial.print("IP address: ");
    Serial.println(WiFi.localIP());

#ifndef SPLASH_H
    // Try to fetch splash.bin ONLY if we didn't show local splash
    Serial.println("Attempting to fetch splash screen...");
    if (client.connect(server_ip, server_port)) {
      client.print(String("GET /eink/splash.bin HTTP/1.1\r\n") +
                   "Host: " + server_ip + "\r\n" + "Connection: close\r\n\r\n");

      String statusLine = client.readStringUntil('\n');
      if (statusLine.indexOf("200 OK") != -1) {
        // Skip headers
        while (client.connected()) {
          String line = client.readStringUntil('\n');
          if (line == "\r")
            break;
        }
        Serial.println("Displaying splash screen...");
        epd.DisplayFromStream(client, 192000);
      } else {
        Serial.println("Splash screen not found, clearing to white.");
        epd.Clear(EPD_7IN3F_WHITE);
      }
      client.stop();
    } else {
      Serial.println("Server connection failed, clearing to white.");
      epd.Clear(EPD_7IN3F_WHITE);
    }
#endif
  } else {
    Serial.print("WiFi Failed! Status: ");
    Serial.println(status);

#ifndef SPLASH_H
    // Only clear if we didn't show a splash screen
    Serial.println("WiFi failed, clearing to white.");
    epd.Clear(EPD_7IN3F_WHITE);
#endif
  }

  // Check firmware version
  String fv = WiFi.firmwareVersion();
  if (fv < WIFI_FIRMWARE_LATEST_VERSION) {
    Serial.println("Please upgrade the firmware");
  }
}

bool isInHistory(int idx) {
  for (int i = 0; i < HISTORY_SIZE; i++) {
    if (history[i] == idx)
      return true;
  }
  return false;
}

void addToHistory(int idx) {
  history[historyIndex] = idx;
  historyIndex = (historyIndex + 1) % HISTORY_SIZE;
}

void loop() {
  Serial.println("Checking for new image...");

  // 1. Fetch Index
  String imageUrl = "";
  if (client.connect(server_ip, server_port)) {
    Serial.println("Connected to server for index");
    client.print(String("GET ") + index_path + " HTTP/1.1\r\n" +
                 "Host: " + server_ip + "\r\n" + "Connection: close\r\n\r\n");

    // Skip headers
    while (client.connected()) {
      String line = client.readStringUntil('\n');
      if (line == "\r") {
        break;
      }
    }

    // Read JSON body
    String jsonString = client.readString();
    JSONVar myObject = JSON.parse(jsonString);

    if (JSON.typeof(myObject) == "undefined") {
      Serial.println("Parsing input failed!");
    } else {
      JSONVar items = myObject["items"];
      int count = items.length();
      if (count > 0) {
        // Smart Shuffle Logic
        int idx = -1;
        int attempts = 0;

        // Try to find an index not in history
        do {
          idx = random(0, count);
          attempts++;
        } while (isInHistory(idx) &&
                 attempts <
                     50); // Give up after 50 tries to avoid infinite loop

        addToHistory(idx);

        imageUrl = (const char *)items[idx]["url"];
        Serial.print("Selected URL (Index ");
        Serial.print(idx);
        Serial.print("): ");
        Serial.println(imageUrl);
      }
    }
    client.stop();
  } else {
    Serial.println("Connection failed");
  }

  // 2. Fetch and Display Image
  if (imageUrl != "") {
    // Extract path from URL
    String path = "";
    if (imageUrl.startsWith("/")) {
      path = imageUrl;
    } else {
      // Fallback for full URLs (remove http://ip:port)
      int pathStart = imageUrl.indexOf("/", 7); // Skip http://
      if (pathStart != -1) {
        path = imageUrl.substring(pathStart);
      }
    }

    // JSON now provides .bin directly

    Serial.print("Fetching raw image: ");
    Serial.println(path);

    if (client.connect(server_ip, server_port)) {
      client.print(String("GET ") + path + " HTTP/1.1\r\n" +
                   "Host: " + server_ip + "\r\n" + "Connection: close\r\n\r\n");

      // Check HTTP Status
      String statusLine = client.readStringUntil('\n');
      Serial.println("Response: " + statusLine);
      if (statusLine.indexOf("200 OK") == -1) {
        Serial.println("Error: Image download failed!");
        client.stop();
        return;
      }

      // Skip headers
      while (client.connected()) {
        String line = client.readStringUntil('\n');
        if (line == "\r") {
          break;
        }
      }

      // Get content length if possible?
      // Just read stream
      Serial.println("Streaming to display...");
      epd.DisplayFromStream(client, 192000); // 800*480/2
      Serial.println("Display update finished.");
      client.stop();
    }
  }

  // Sleep
  Serial.print("Sleeping for ");
  Serial.print(SLEEP_SECONDS);
  Serial.println(" seconds...");
  epd.Sleep();
  delay(SLEEP_SECONDS * 1000);

  // Re-init display after waking up
  epd.Init();
}