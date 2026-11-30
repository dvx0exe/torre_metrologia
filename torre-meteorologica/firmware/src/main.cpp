#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Bonezegei_DHT11.h>
#include "secrets.h"
#include "ca_cert.h"

const char* ssid = SECRET_SSID;
const char* password = SECRET_PASS;
const char* serverUrl = SECRET_SERVER_URL;
String TOKEN = SECRET_TOKEN;

const int PINO_ANEMOMETRO = 4;
const int PINO_LED = 13;
const int PINO_PLUVIOMETRO = 3;
const int PINO_DHT = 2;

const unsigned long INTERVALO_MEDICAO = 5000;
const float RAIO_METROS = 0.147;
const float PI_VAL = 3.14159265;
const float MM_POR_PULSO = 0.25;
const unsigned long TEMPO_DEBOUNCE = 200;

unsigned long millisAnterior = 0;
volatile unsigned long pulsosAnemometro = 0;
volatile unsigned long contagemPluviometro = 0;
volatile unsigned long ultimoTempoPulso = 0;

Bonezegei_DHT11 dht(PINO_DHT);
float temperatura = 0.0;
int humidade = 0;

void IRAM_ATTR contabilizarPulsoPluviometro() {
  unsigned long tempoAtual = millis();
  if ((tempoAtual - ultimoTempoPulso) > TEMPO_DEBOUNCE) {
    contagemPluviometro++;
    ultimoTempoPulso = tempoAtual;
  }
}

void IRAM_ATTR contabilizarPulsoAnemometro() {
  pulsosAnemometro++;
  digitalWrite(PINO_LED, !digitalRead(PINO_LED));
}

void enviarDadosHTTPServer(float chuva, float temp, float umid, float vento);

void setup() {
  Serial.begin(115200);
  while (!Serial) { yield(); }
  Serial.println("\nA iniciar sensores da Estacao Meteorologica...");

  pinMode(PINO_ANEMOMETRO, INPUT_PULLUP);
  pinMode(PINO_LED, OUTPUT);
  attachInterrupt(digitalPinToInterrupt(PINO_ANEMOMETRO), contabilizarPulsoAnemometro, FALLING);

  pinMode(PINO_PLUVIOMETRO, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PINO_PLUVIOMETRO), contabilizarPulsoPluviometro, FALLING);

  dht.begin();

  WiFi.begin(ssid, password);
  Serial.print("Conectando ao Wi-Fi");
  int tentativasWiFi = 0;
  while (WiFi.status() != WL_CONNECTED && tentativasWiFi < 20) {
    delay(500);
    Serial.print(".");
    tentativasWiFi++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nConectado a rede com sucesso!");
    configTime(0, 0, "a.st1.ntp.br", "pool.ntp.org");
    Serial.print("Sincronizando hora via NTP");
    time_t agora = time(nullptr);
    int tentativasNTP = 0;
    while (agora < 1700000000 && tentativasNTP < 20) {
      delay(500);
      Serial.print(".");
      agora = time(nullptr);
      tentativasNTP++;
    }
    Serial.println(agora < 1700000000 ? " falhou" : " OK");
  } else {
    Serial.println("\nWi-Fi offline. Leituras locais ativas.");
  }

  Serial.println("Sistema unificado iniciado. A aguardar leituras...\n");
}

void loop() {
  unsigned long millisAtual = millis();

  if (millisAtual - millisAnterior >= INTERVALO_MEDICAO) {
    millisAnterior = millisAtual;

    noInterrupts();
    unsigned long pulsosAtuaisVento = pulsosAnemometro;
    unsigned long pulsosAtuaisChuva = contagemPluviometro;
    pulsosAnemometro = 0;
    contagemPluviometro = 0;
    interrupts();

    float rpm = (pulsosAtuaisVento * 60.0) / (INTERVALO_MEDICAO / 1000.0);
    float velVentoMS = (2.0 * PI_VAL * RAIO_METROS * rpm) / 60.0;
    float velVentoKMH = velVentoMS * 3.6;
    float volumeChuva = pulsosAtuaisChuva * MM_POR_PULSO;

    bool leituraSucesso = dht.getData();
    float tempEnviar = NAN;
    float umidEnviar = NAN;

    if (leituraSucesso) {
      temperatura = dht.getTemperature();
      humidade = dht.getHumidity();
      tempEnviar = temperatura;
      umidEnviar = humidade;
    }

    Serial.println("========== RELATORIO DA ESTACAO ==========");
    Serial.print("Vento: ");
    Serial.print(velVentoKMH, 2);
    Serial.print(" km/h (");
    Serial.print(rpm);
    Serial.println(" RPM)");

    Serial.print("Chuva na janela: ");
    Serial.print(volumeChuva, 2);
    Serial.print(" mm (");
    Serial.print(pulsosAtuaisChuva);
    Serial.println(" pulsos)");

    Serial.print("Clima: ");
    if (leituraSucesso || temperatura != 0.0) {
      Serial.print(temperatura, 1);
      Serial.print(" C | Humidade: ");
      Serial.print(humidade);
      Serial.println(" %");
    } else {
      Serial.println("Aguardando estabilizacao do DHT11...");
    }
    Serial.println("==========================================\n");

    enviarDadosHTTPServer(volumeChuva, tempEnviar, umidEnviar, velVentoKMH);
  }
}

void enviarDadosHTTPServer(float chuva, float temp, float umid, float vento) {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  time_t agora = time(nullptr);
  if (agora < 1700000000) {
    Serial.println("[NTP] Aguardando sincronizacao valida antes do envio.");
    return;
  }

  WiFiClientSecure client;
  client.setCACert(ROOT_CA);

  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(8000);

  if (!http.begin(client, serverUrl)) {
    return;
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + TOKEN);

  JsonDocument doc;
  doc["ts"] = (int64_t)agora;
  doc["janela_s"] = (int)(INTERVALO_MEDICAO / 1000);
  doc["radiacao_wm2"] = 0.0;
  doc["chuva_mm"] = chuva;
  doc["vento_kmh"] = vento;

  if (isnan(temp)) doc["temperatura_c"] = nullptr; else doc["temperatura_c"] = temp;
  if (isnan(umid)) doc["umidade_pct"] = nullptr; else doc["umidade_pct"] = umid;

  String jsonString;
  serializeJson(doc, jsonString);

  int httpResponseCode = http.POST(jsonString);

  if (httpResponseCode > 0) {
    Serial.print("[HTTP] Status: ");
    Serial.println(httpResponseCode);
    if (httpResponseCode >= 400) {
      Serial.println(http.getString());
    }
  } else {
    Serial.print("[HTTP] Falha no POST: ");
    Serial.println(http.errorToString(httpResponseCode).c_str());
  }

  http.end();
}
