#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <Network.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Adafruit_SHT31.h>
#include <BH1750.h>
#include <LiquidCrystal_I2C.h>
#include <time.h>
#include <math.h>
#include <algorithm>
#include "config.h"
#include "secrets.h"
#include "ca_cert.h"

Adafruit_SHT31 sht;
BH1750 bh;
LiquidCrystal_I2C lcd(LCD_ADDRESS,16,2);
// Separate network task prevents TLS reconnects blocking local control.
WiFiClientSecure tls;
PubSubClient mqtt(tls);
struct State {
 float temp=NAN, hum=NAN, lux=NAN, soil=NAN;
 int raw=0, waterRaw=1;
 uint32_t rejected=0;
 bool wet=false, pump=false, light=false, pumpRequest=false, lightRequest=false;
 bool fault=true, lockout=true, manual=false, schedule=false;
};
State state, published;
SemaphoreHandle_t mutex;
struct Command { bool manual=false,pump=false,light=false; uint32_t at=0; };
Command command;
bool online=false;
bool shtOK=false,bhOK=false,wetPending=false,soilDemand=false;
uint32_t wetSince=0,pumpSince=0,pumpStopped=0;
bool resting=false;
String topic(const char* suffix){return String(TOPIC)+suffix;}
void relay(int pin,bool on){
 digitalWrite(pin,(on && ENABLE_RELAYS)==RELAY_ACTIVE_LOW?LOW:HIGH);
}
void sampleWater(uint32_t now){
 state.waterRaw=digitalRead(WATER_PIN);
 bool detected=state.waterRaw==(WATER_ACTIVE_HIGH?HIGH:LOW);
 if(!detected){wetPending=false;state.wet=false;}
 else {
  if(!wetPending){wetPending=true;wetSince=now;}
  if(now-wetSince>=WATER_WET_CONFIRM_MS)state.wet=true;
 }
}
void sampleSensors(){
 int a[9];
 for(int &v:a){v=analogRead(SOIL_PIN);delay(3);}
 std::sort(a,a+9);
 int median=a[4], kept[9], n=0;
 for(int v:a){if(abs(v-median)<=SOIL_OUTLIER_ADC)kept[n++]=v;else state.rejected++;}
 state.raw=kept[n/2];
 state.soil=(n>=5 && state.raw>5 && state.raw<4090)?
  constrain(100.0f*(SOIL_DRY-state.raw)/(SOIL_DRY-SOIL_WET),0.0f,100.0f):NAN;
 state.temp=shtOK?sht.readTemperature():NAN;
 state.hum=shtOK?sht.readHumidity():NAN;
 state.lux=bhOK?bh.readLightLevel():NAN;
 if(state.lux<0)state.lux=NAN;
}
bool scheduleAllowed(){
 time_t t=time(nullptr); if(t<1700000000)return false;
 struct tm local; localtime_r(&t,&local);
 int h=local.tm_hour;
 return LIGHT_START_HOUR<LIGHT_END_HOUR?
 h>=LIGHT_START_HOUR && h<LIGHT_END_HOUR:
 h>=LIGHT_START_HOUR || h<LIGHT_END_HOUR;
}
void control(uint32_t now){
 Command c; bool net;
 xSemaphoreTake(mutex,portMAX_DELAY);c=command;net=online;xSemaphoreGive(mutex);
 state.manual=c.manual && net && now-c.at<MANUAL_MS;
 if(isfinite(state.soil)){
  if(state.soil<35)soilDemand=true;
  else if(state.soil>55)soilDemand=false;
 }else soilDemand=false;
 state.schedule=scheduleAllowed();
 state.fault=!isfinite(state.soil)||!isfinite(state.temp)||!isfinite(state.hum)||!isfinite(state.lux);
 state.pumpRequest=state.manual?c.pump:soilDemand;
 state.lightRequest=state.manual?c.light:(isfinite(state.lux)&&state.lux<TARGET_LUX&&state.schedule);
 if(resting && now-pumpStopped>=PUMP_REST_MS)resting=false;
 if(state.pump && now-pumpSince>=PUMP_MAX_MS){resting=true;pumpStopped=now;}
 state.lockout=!state.wet||!isfinite(state.soil)||resting;
 bool next=ENABLE_RELAYS&&state.pumpRequest&&!state.lockout;
 if(next&&!state.pump)pumpSince=now;
 if(!next&&state.pump){resting=true;pumpStopped=now;state.lockout=true;}
 state.pump=next;
 state.light=ENABLE_RELAYS&&state.lightRequest&&isfinite(state.lux)&&state.schedule;
 relay(PUMP_PIN,state.pump);relay(LIGHT_PIN,state.light);
 digitalWrite(SYSTEM_LED,HIGH);
 digitalWrite(PUMP_LED,state.pump);digitalWrite(LIGHT_LED,state.light);
 bool warn=state.fault||!state.wet;
 digitalWrite(WARNING_LED,warn);
 if(BUZZER_PIN>=0)digitalWrite(BUZZER_PIN,warn);
}
void line(int row,const char* s){
 char b[17];snprintf(b,sizeof(b),"%-16.16s",s);lcd.setCursor(0,row);lcd.print(b);
}
void display(uint32_t now){
 char a[32],b[32];
 switch((now/PAGE_MS)%3){
 case 0:
  snprintf(a,sizeof(a),"Temp: %.1f C",state.temp);
  snprintf(b,sizeof(b),"Hum:  %.1f %%",state.hum);break;
 case 1:
  snprintf(a,sizeof(a),"Lux: %.0f",state.lux);
  snprintf(b,sizeof(b),"Soil: %.1f %%",state.soil);break;
 default:
  snprintf(a,sizeof(a),"Water: %s",state.wet?"OK":"LOW");
  snprintf(b,sizeof(b),"P:%s L:%s",state.pump?"ON":"OFF",state.light?"ON":"OFF");break;
 }
 line(0,a);line(1,b);
}
void callback(char* t,byte* payload,unsigned int length){
 if(String(t)!=topic("/command"))return;
 JsonDocument d;if(deserializeJson(d,payload,length))return;
 const char* mode=d["mode"]|"";
 Command c;
 if(strcmp(mode,"auto")==0)c.manual=false;
 else if(strcmp(mode,"manual")==0 && d["pump"].is<bool>() && d["light"].is<bool>()){
  c.manual=true;c.pump=d["pump"].as<bool>();c.light=d["light"].as<bool>();c.at=millis();
 }else return;
 xSemaphoreTake(mutex,portMAX_DELAY);command=c;xSemaphoreGive(mutex);
}
void number(JsonDocument& d,const char* key,float v){if(isfinite(v))d[key]=v;else d[key]=nullptr;}
void telemetry(){
 State s;xSemaphoreTake(mutex,portMAX_DELAY);s=published;xSemaphoreGive(mutex);
 JsonDocument d;
 number(d,"temperature_c",s.temp);number(d,"humidity_pct",s.hum);
 number(d,"lux",s.lux);number(d,"soil_pct",s.soil);d["soil_raw"]=s.raw;
 d["rejected_readings_count"]=s.rejected;
 d["water_sufficient"]=s.wet;d["water_status"]=s.wet?"sufficient":"low";
 d["water_gpio"]=s.waterRaw;d["distance_cm"]=nullptr;d["water_pct"]=nullptr;
 d["pump_requested"]=s.pumpRequest;d["light_requested"]=s.lightRequest;
 d["pump_on"]=s.pump;d["light_on"]=s.light;d["relays_enabled"]=ENABLE_RELAYS;
 d["pump_lockout"]=s.lockout;d["sensor_fault"]=s.fault;
 d["mode"]=s.manual?"manual":"auto";d["schedule_allowed"]=s.schedule;
 d["telemetry_available"]=true;d["uptime_ms"]=millis();
 char buf[1024];serializeJson(d,buf,sizeof(buf));mqtt.publish(topic("/telemetry").c_str(),buf,false);
}
void network(void*){
 WiFi.mode(WIFI_STA);WiFi.begin(WIFI_SSID,WIFI_PASSWORD);
 configTime(8*3600,0,"pool.ntp.org","time.google.com");
 tls.setCACert(MQTT_CA);tls.setHandshakeTimeout(5);
 mqtt.setServer(MQTT_HOST,MQTT_PORT);mqtt.setCallback(callback);
 mqtt.setBufferSize(1536);mqtt.setSocketTimeout(5);
 uint32_t attempt=millis()-10000,last=millis()-TELEMETRY_MS;
 for(;;){
  uint32_t now=millis();
  if(WiFi.status()==WL_CONNECTED && time(nullptr)>1700000000){
   if(!mqtt.connected()&&now-attempt>=10000){
    attempt=now;
    String id="hydroponics-"+String((uint32_t)ESP.getEfuseMac(),HEX);
    if(mqtt.connect(id.c_str(),MQTT_USER,MQTT_PASSWORD,topic("/status").c_str(),1,true,"offline")){
     mqtt.subscribe(topic("/command").c_str(),1);
     mqtt.publish(topic("/status").c_str(),"online",true);
    }
   }
   if(mqtt.connected()){
    mqtt.loop();
    if(now-last>=TELEMETRY_MS){last=now;telemetry();}
   }
  }else if(mqtt.connected())mqtt.disconnect();
  bool connected=WiFi.status()==WL_CONNECTED&&mqtt.connected();
  xSemaphoreTake(mutex,portMAX_DELAY);online=connected;if(!online)command.manual=false;xSemaphoreGive(mutex);
  vTaskDelay(pdMS_TO_TICKS(50));
 }
}
void setup(){
 Serial.begin(115200);
 for(int pin:{PUMP_PIN,LIGHT_PIN}){digitalWrite(pin,RELAY_ACTIVE_LOW?HIGH:LOW);pinMode(pin,OUTPUT);relay(pin,false);}
 for(int pin:{SYSTEM_LED,PUMP_LED,LIGHT_LED,WARNING_LED}){pinMode(pin,OUTPUT);digitalWrite(pin,LOW);}
 if(BUZZER_PIN>=0){pinMode(BUZZER_PIN,OUTPUT);digitalWrite(BUZZER_PIN,LOW);}
 pinMode(WATER_PIN,INPUT);pinMode(SOIL_PIN,INPUT);analogReadResolution(12);
 Wire.begin(21,22);Wire.setClock(100000);Wire.setTimeOut(50);
 lcd.init();lcd.backlight();line(0,"Hydroponics");line(1,"Starting...");
 shtOK=sht.begin(0x44);bhOK=bh.begin(BH1750::CONTINUOUS_HIGH_RES_MODE);
 mutex=xSemaphoreCreateMutex();
 xTaskCreatePinnedToCore(network,"network",12288,nullptr,1,nullptr,0);
}
void loop(){
 static uint32_t lastSample=millis()-SAMPLE_MS,lastDisplay=0,lastDebug=0;
 uint32_t now=millis();sampleWater(now);
 if(now-lastSample>=SAMPLE_MS){lastSample=now;sampleSensors();}
 now=millis();control(now);
 if(now-lastDisplay>=250){lastDisplay=now;display(now);}
 if(now-lastDebug>=500){
  lastDebug=now;
  Serial.printf("[WATER] GPIO26=%d | confirmed=%s | pump=%d | request=%d | light=%d | soil=%.1f | rejected=%lu\n",
   state.waterRaw,state.wet?"WET":"DRY",state.pump,state.pumpRequest,state.light,state.soil,(unsigned long)state.rejected);
 }
 xSemaphoreTake(mutex,portMAX_DELAY);published=state;xSemaphoreGive(mutex);
 delay(20);
}
