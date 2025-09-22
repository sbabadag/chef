// CYD (ESP32-2432S028) Chef Screen — Supabase + LovyanGFX UI
// Tested with: ESP32, LovyanGFX v1, ArduinoJson, Arduino core 2.0.x
// What it does: Wi-Fi → Supabase login → polls orders → shows cards
// Tap a card to cycle status: new → preparing → ready → delivered

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <LovyanGFX.hpp>

// ----------------- CREDENTIALS -----------------
const char* WIFI_SSID = "AVM GRUP2";
const char* WIFI_PASS = "AVMGRUP2023";

const char* SUPABASE_URL   = "https://bhafjanccabvsoekrzgd.supabase.co";
const char* SUPABASE_ANON  = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6ImJoYWZqYW5jY2FidnNvZWtyemdkIiwicm9sZSI6ImFub24iLCJpYXQiOjE3NTg1NDE1MjcsImV4cCI6MjA3NDExNzUyN30.dRuD1dqOnkmqARCEybkYNinkrxVnslvRJ7DpN2aGPoc";

// Create a Supabase Auth user for the chef in Dashboard → Authentication → Users
const char* CHEF_EMAIL     = "sbabadag@gmail.com";
const char* CHEF_PASSWORD  = "123456";

// ----------------- LovyanGFX config for ESP32-2432S028 -----------------
class LGFX_ESP32_2432S028 : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341      _panel;
  lgfx::Bus_SPI            _bus;
  lgfx::Light_PWM          _light;
  lgfx::Touch_XPT2046      _touch;
public:
  LGFX_ESP32_2432S028() {
    { // SPI bus for panel
      auto cfg = _bus.config();
      cfg.spi_host   = VSPI_HOST;
      cfg.spi_mode   = 0;
      cfg.freq_write = 40000000;
      cfg.freq_read  = 16000000;
      cfg.pin_sclk   = 18;
      cfg.pin_mosi   = 23;
      cfg.pin_miso   = 19;
      cfg.pin_dc     = 15;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    { // panel config
      auto cfg = _panel.config();
      cfg.pin_cs        = 5;
      cfg.pin_rst       = 33;
      cfg.pin_busy      = -1;
      cfg.panel_width   = 240;
      cfg.panel_height  = 320;
      cfg.memory_width  = 240;
      cfg.memory_height = 320;
      cfg.offset_x      = 0;
      cfg.offset_y      = 0;
      cfg.offset_rotation = 0;
      cfg.readable      = true;
      cfg.invert        = false;
      cfg.rgb_order     = false;
      cfg.dlen_16bit    = false;
      cfg.bus_shared    = true;
      _panel.config(cfg);
    }
    { // backlight (GPIO32)
      auto cfg = _light.config();
      cfg.pin_bl = 32;
      cfg.invert = false;
      cfg.freq   = 44100;
      cfg.pwm_channel = 7;
      _light.config(cfg);
      _panel.setLight(&_light);
    }
    { // touch (XPT2046 on same SPI)
      auto cfg = _touch.config();
      cfg.x_min      = 200;
      cfg.x_max      = 3900;
      cfg.y_min      = 240;
      cfg.y_max      = 3900;
      cfg.pin_int    = 36; // T_IRQ
      cfg.bus_shared = true;
      cfg.offset_rotation = 0;

      cfg.spi_host = VSPI_HOST;
      cfg.pin_sclk = 18;
      cfg.pin_mosi = 23;
      cfg.pin_miso = 19;
      cfg.pin_cs   = 4;    // T_CS
      cfg.freq     = 1000000;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
    }
    setPanel(&_panel);
  }
} tft;

// ----------------- Data model -----------------
struct Order {
  String id, room, item, note, status, created_at;
  int qty;
};
static const int MAX_ORDERS = 10;
Order orders[MAX_ORDERS];
int nOrders = 0;

// UI metrics (landscape)
static const int W = 320;
static const int H = 240;
static const int CARD_H = 48;
static const int CARD_Y0 = 36;
static const int CARD_GAP = 4;

WiFiClientSecure net;
String access_token;

// ----------------- HTTP helpers -----------------
bool httpPOST(const String& url, const String& body, String& resp, const String& bearer="") {
  HTTPClient http; http.begin(net, url);
  http.addHeader("Content-Type", "application/json");
  if(bearer.length()) http.addHeader("Authorization", "Bearer " + bearer);
  int code = http.POST(body);
  resp = http.getString();
  http.end();
  return code >= 200 && code < 300;
}
bool httpGET(const String& url, String& resp, const String& bearer="", const String& apikey="") {
  HTTPClient http; http.begin(net, url);
  if(bearer.length()) http.addHeader("Authorization", "Bearer " + bearer);
  if(apikey.length())  http.addHeader("apikey", apikey);
  int code = http.GET();
  resp = http.getString();
  http.end();
  return code >= 200 && code < 300;
}
bool httpPATCH(const String& url, const String& body, String& resp, const String& bearer="") {
  HTTPClient http; http.begin(net, url);
  http.addHeader("Content-Type", "application/json");
  if(bearer.length()) http.addHeader("Authorization", "Bearer " + bearer);
  int code = http.sendRequest("PATCH", (uint8_t*)body.c_str(), body.length());
  resp = http.getString();
  http.end();
  return code >= 200 && code < 300;
}

// ----------------- Supabase API -----------------
bool supaLogin(){
  String url = String(SUPABASE_URL) + "/auth/v1/token?grant_type=password";
  StaticJsonDocument<256> body;
  body["email"] = CHEF_EMAIL;
  body["password"] = CHEF_PASSWORD;
  String s; serializeJson(body, s);
  String resp;
  if(!httpPOST(url, s, resp)) return false;

  StaticJsonDocument<1024> doc;
  if(deserializeJson(doc, resp)) return false;
  access_token = (const char*)doc["access_token"];
  return access_token.length() > 0;
}

bool fetchOrders(){
  String url = String(SUPABASE_URL) + "/rest/v1/orders"
    "?select=id,room,item,qty,note,status,created_at"
    "&status=in.(new,preparing,ready)"
    "&order=created_at.desc"
    "&limit=10";
  String resp;
  if(!httpGET(url, resp, access_token, SUPABASE_ANON)) return false;

  StaticJsonDocument<8192> doc;
  if(deserializeJson(doc, resp)) return false;

  nOrders = 0;
  for(JsonObject o : doc.as<JsonArray>()){
    if(nOrders >= MAX_ORDERS) break;
    orders[nOrders].id = (const char*)o["id"];
    orders[nOrders].room = (const char*)o["room"];
    orders[nOrders].item = o["item"].isNull() ? "" : (const char*)o["item"];
    orders[nOrders].qty = (int)o["qty"];
    orders[nOrders].note = o["note"].isNull() ? "" : (const char*)o["note"];
    orders[nOrders].status = (const char*)o["status"];
    orders[nOrders].created_at = (const char*)o["created_at"];
    nOrders++;
  }
  return true;
}

bool updateStatus(const String& id, const String& next){
  String url = String(SUPABASE_URL) + "/rest/v1/orders?id=eq." + id;
  StaticJsonDocument<64> body;
  body["status"] = next;
  String s; serializeJson(body, s);
  String resp;
  return httpPATCH(url, s, resp, access_token);
}

// ----------------- UI helpers -----------------
uint16_t statusColor(const String& s){
  if(s == "ready")      return 0x07E0; // green
  if(s == "preparing")  return 0xFFE0; // yellow
  if(s == "delivered")  return 0xC618; // gray
  return 0x07FF; // cyan for new
}

void drawHeader(const char* msg){
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE);
  tft.setTextSize(2);
  tft.setCursor(8, 6);
  tft.print(msg);
}

void drawOrders(){
  drawHeader("Siparisler (dokun: durum ilerlet)");
  int y = CARD_Y0;
  for(int i=0;i<nOrders;i++){
    uint16_t col = statusColor(orders[i].status);
    tft.fillRoundRect(6, y, W-12, CARD_H, 8, col);
    tft.setTextColor(TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(12, y+8);
    // Room + qty + item
    tft.printf("%s  x%d  [%s]", orders[i].room.c_str(), orders[i].qty, orders[i].item.c_str());
    // Note line (small)
    tft.setTextSize(1);
    tft.setCursor(12, y+28);
    tft.printf("Not: %s  | %s", orders[i].note.c_str(), orders[i].status.c_str());
    y += CARD_H + CARD_GAP;
  }
  if(nOrders == 0){
    tft.setTextColor(TFT_LIGHTGREY);
    tft.setTextSize(2);
    tft.setCursor(12, CARD_Y0+8);
    tft.print("Bekleyen siparis yok.");
  }
}

int hitIndex(int16_t tx, int16_t ty){
  if(ty < CARD_Y0) return -1;
  int idx = (ty - CARD_Y0) / (CARD_H + CARD_GAP);
  if(idx >= 0 && idx < nOrders){
    int y = CARD_Y0 + idx * (CARD_H + CARD_GAP);
    if(tx >= 6 && tx <= W-6 && ty >= y && ty <= y + CARD_H) return idx;
  }
  return -1;
}

String nextStatus(const String& s){
  if(s == "new")        return "preparing";
  if(s == "preparing")  return "ready";
  if(s == "ready")      return "delivered";
  return "delivered";
}

// ----------------- Setup / Loop -----------------
unsigned long lastPoll = 0;

void setup(){
  tft.init();
  tft.setRotation(1); // landscape 320x240
  tft.setBrightness(220);

  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE);
  tft.setTextSize(2);
  tft.setCursor(8, 8); tft.print("WiFi baglaniyor...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t start = millis();
  while(WiFi.status() != WL_CONNECTED){
    delay(250);
    if(millis() - start > 20000) break;
  }
  tft.fillScreen(TFT_BLACK);
  if(WiFi.status() != WL_CONNECTED){
    tft.setCursor(8, 8); tft.print("WiFi HATA");
    return;
  }
  tft.setCursor(8, 8); tft.print("Supabase giris...");
  net.setInsecure(); // For production, install root CA and verify hostname.

  bool ok=false;
  for(int i=0;i<6;i++){ if(supaLogin()){ ok=true; break; } delay(1200); }
  if(!ok){
    tft.fillScreen(TFT_BLACK);
    tft.setCursor(8,8); tft.print("Giris HATA");
    return;
  }
  fetchOrders();
  drawOrders();
}

void loop(){
  // poll list
  if(millis() - lastPoll > 3000){
    lastPoll = millis();
    if(fetchOrders()) drawOrders();
  }

  // touch
  int16_t tx, ty;
  if(tft.getTouch(&tx, &ty)){
    int idx = hitIndex(tx, ty);
    if(idx >= 0){
      String ns = nextStatus(orders[idx].status);
      if(updateStatus(orders[idx].id, ns)){
        orders[idx].status = ns;
        drawOrders();
      } else {
        // show brief error banner
        tft.fillRect(0, 0, W, 18, TFT_RED);
        tft.setTextColor(TFT_WHITE); tft.setTextSize(1); tft.setCursor(6,4);
        tft.print("Durum guncelleme HATA");
        delay(700);
        drawOrders();
      }
      delay(250); // debounce
    }
  }

  delay(15);
}
