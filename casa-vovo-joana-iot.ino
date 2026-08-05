#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <math.h>
#include "DHT.h"
#include "config.h"

const char* ssid = WIFI_SSID;
const char* password = WIFI_PASSWORD;
const String botToken = TELEGRAM_BOT_TOKEN;
const String chatId = TELEGRAM_CHAT_ID;

#define DHTPIN D6
#define DHTTYPE DHT11

DHT dht(DHTPIN, DHTTYPE);

const int pinPir = D2;
const int pinPorta = D5;
const int pinVibracaoAnalog = A0;
const int pinBuzzer = D0;

const float TEMP_LIMITE_ALERTA = 30.0;
const float UMI_LIMITE_ALERTA = 30.0;

bool emEmergenciaSOS = false;
bool alertaTempAtivo = false;

int ultimoEstadoPir = LOW;
int ultimoEstadoPorta = HIGH;
float ultimaTemp = 0;
float ultimaUmi = 0;
int ultimaVibracaoBruta = 0;
float ultimaMagnitudeRichter = 0.0;

unsigned long tempoAnteriorDHT = 0;
const long intervaloDHT = 3000;
unsigned long tempoUltimaVibracao = 0;

unsigned long tempoUltimoAlertaUmi = 0;
const unsigned long cooldownAlertaUmi = 1800000;

ESP8266WebServer server(80);

String ultimosLogs[5] = {"", "", "", "", ""};

void registrarLog(String mensagem) {
  unsigned long seg = millis() / 1000;
  String logFormatado = "[" + String(seg) + "s] " + mensagem;
  Serial.println(logFormatado);
  for (int i = 4; i > 0; i--) {
    ultimosLogs[i] = ultimosLogs[i - 1];
  }
  ultimosLogs[0] = logFormatado;
}

void apitarBuzzer(int duracaoMs, int repeticoes = 1) {
  for (int i = 0; i < repeticoes; i++) {
    digitalWrite(pinBuzzer, LOW);
    delay(duracaoMs);
    digitalWrite(pinBuzzer, HIGH);
    if (repeticoes > 1) delay(80);
  }
}

float converterParaRichter(int rawAnalog) {
  int delta = rawAnalog - 15;
  if (delta <= 3) return 0.0;
  float magnitude = 1.0 + (log10(delta) / 3.0) * 6.8;
  if (magnitude > 8.0) magnitude = 8.0;
  return magnitude;
}

void enviarTelegram(String mensagem) {
  if (WiFi.status() == WL_CONNECTED) {
    WiFiClientSecure client;
    client.setInsecure();
    client.setBufferSizes(512, 512);
    HTTPClient http;
    String url = "https://api.telegram.org/bot" + botToken + "/sendMessage";
    if (http.begin(client, url)) {
      http.addHeader("Content-Type", "application/json");
      String payload = "{\"chat_id\":\"" + chatId + "\",\"text\":\"" + mensagem + "\",\"parse_mode\":\"Markdown\"}";
      int code = http.POST(payload);
      http.end();
      registrarLog("Telegram enviado (Status: " + String(code) + ")");
    }
  } else {
    registrarLog("Erro Telegram: Wi-Fi desconectado");
  }
}

void handleSOS() {
  emEmergenciaSOS = true;
  registrarLog("🚨 EMERGÊNCIA SOS ATIVADA VIA WEB");
  server.send(200, "application/json", "{\"status\":\"SOS_ACTIVATED\"}");
  apitarBuzzer(200, 5);
  enviarTelegram("🚨 *ALERTA MÁXIMO DE EMERGÊNCIA!*\nO *Botão SOS* foi pressionado via interface!");
}

void handleResetSOS() {
  emEmergenciaSOS = false;
  registrarLog("✅ Alerta SOS desativado via WEB");
  server.send(200, "application/json", "{\"status\":\"SOS_RESET\"}");
  enviarTelegram("✅ Alerta de emergência SOS finalizado.");
}

void handleData() {
  String json = "{";
  json += "\"temperatura\":" + String(isnan(ultimaTemp) ? 0 : ultimaTemp, 1) + ",";
  json += "\"umidade\":" + String(isnan(ultimaUmi) ? 0 : ultimaUmi, 1) + ",";
  json += "\"porta\":\"" + String(digitalRead(pinPorta) == LOW ? "FECHADA" : "ABERTA") + "\",";
  json += "\"movimento\":\"" + String(digitalRead(pinPir) == HIGH ? "MOVIMENTO DETECTADO" : "AMBIENTE CALMO") + "\",";
  json += "\"vibracaoBruta\":" + String(ultimaVibracaoBruta) + ",";
  json += "\"richter\":" + String(ultimaMagnitudeRichter, 1) + ",";
  json += "\"sos\":" + String(emEmergenciaSOS ? "true" : "false") + ",";
  json += "\"rssi\":" + String(WiFi.RSSI()) + ",";
  json += "\"logs\":[";
  for (int i = 0; i < 5; i++) {
    json += "\"" + ultimosLogs[i] + "\"";
    if (i < 4) json += ",";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

void handleRoot() {
  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="pt-BR">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Central Vovó Joana</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; font-family: sans-serif; }
    body { background-color: #0f172a; color: #f8fafc; padding: 15px; display: flex; flex-direction: column; align-items: center; }
    .header { text-align: center; margin-bottom: 10px; }
    .header h1 { font-size: 1.4rem; color: #38bdf8; }
    .card { background: #1e293b; border-radius: 12px; padding: 15px; margin-bottom: 10px; width: 100%; max-width: 400px; }
  </style>
</head>
<body>
  <div class="header"><h1>🏡 Casa da Vovó Joana</h1></div>
  <div class="card">
    <p>Temp: <span id="temp">--</span> °C | Umidade: <span id="umi">--</span> %</p>
  </div>
  <script>
    async function atualizar() {
      try {
        const res = await fetch('/data');
        const data = await res.json();
        document.getElementById('temp').innerText = data.temperatura;
        document.getElementById('umi').innerText = data.umidade;
      } catch(e){}
    }
    setInterval(atualizar, 1000);
  </script>
</body>
</html>
)rawliteral";
  server.send(200, "text/html", html);
}

void setup() {
  Serial.begin(74880);
  delay(1000);

  registrarLog("Iniciando Central Vovó Joana...");

  pinMode(pinPir, INPUT);
  pinMode(pinPorta, INPUT_PULLUP);
  pinMode(pinBuzzer, OUTPUT);
  digitalWrite(pinBuzzer, HIGH);

  ultimoEstadoPir = digitalRead(pinPir);
  ultimoEstadoPorta = digitalRead(pinPorta);

  dht.begin();

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);
  
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }

  MDNS.begin("vovo-joana");

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.on("/sos", handleSOS);
  server.on("/resetsos", handleResetSOS);
  server.begin();

  registrarLog("Servidor Web na porta 80 iniciado.");
  apitarBuzzer(150, 1);
}

void loop() {
  MDNS.update();
  server.handleClient();

  int estadoPir = digitalRead(pinPir);
  int estadoPorta = digitalRead(pinPorta);
  
  ultimaVibracaoBruta = analogRead(pinVibracaoAnalog);
  ultimaMagnitudeRichter = converterParaRichter(ultimaVibracaoBruta);

  if (estadoPorta != ultimoEstadoPorta) {
    ultimoEstadoPorta = estadoPorta;
    if (estadoPorta == HIGH) {
      registrarLog("🚪 Alerta: Porta foi ABERTA");
      apitarBuzzer(100, 2);
      enviarTelegram("🚪 *ALERTA:* A porta foi *ABERTA*!");
    }
  }

  if (millis() - tempoAnteriorDHT >= intervaloDHT) {
    tempoAnteriorDHT = millis();
    float u = dht.readHumidity();
    float t = dht.readTemperature();
    if (!isnan(u) && !isnan(t)) {
      ultimaTemp = t;
      ultimaUmi = u;
    }
  }
}
