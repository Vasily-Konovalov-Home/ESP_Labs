#include <WiFi.h>
#include <WebServer.h>
#include "SPIFFS.h"

#define POT_PIN 33
#define FILE_PATH "/data.txt"

#define BUFFER_SIZE 120

const char* ssid = "ESP32_POT";
const char* password = "12345678";

IPAddress local_ip(192,168,4,1);
IPAddress gateway(192,168,4,1);
IPAddress subnet(255,255,255,0);

WebServer server(80);

int values[BUFFER_SIZE];
unsigned long timesArr[BUFFER_SIZE];

int bufferIndex = 0;
bool bufferFilled = false;

unsigned long lastRead = 0;
unsigned long lastFileWrite = 0;

void addValue(int value)
{
    values[bufferIndex] = value;
    timesArr[bufferIndex] = millis();

    bufferIndex++;

    if(bufferIndex >= BUFFER_SIZE)
    {
        bufferIndex = 0;
        bufferFilled = true;
    }
}

void writeFile(int value)
{
    File file = SPIFFS.open(FILE_PATH, FILE_APPEND);

    if(file)
    {
        file.printf("%lu,%d\n", millis(), value);
        file.close();
    }
}

String makeJSON()
{
    String json = "[";

    int count = bufferFilled ? BUFFER_SIZE : bufferIndex;

    for(int i=0;i<count;i++)
    {
        int idx = bufferFilled ? (bufferIndex + i) % BUFFER_SIZE : i;

        if(i>0) json += ",";

        json += "{\"t\":\"";
        json += timesArr[idx];
        json += "\",\"v\":";
        json += values[idx];
        json += "}";
    }

    json += "]";

    return json;
}

void handleData()
{
    server.send(200,"application/json",makeJSON());
}

String getHTML()
{
return R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<title>Potentiometer Monitor</title>

<script src="https://cdn.jsdelivr.net/npm/chart.js"></script>

<style>

body{
margin:0;
background:#0f1117;
color:#e6e6e6;
font-family:Segoe UI,Roboto,Arial;
}

.container{
max-width:1100px;
margin:auto;
padding:30px;
}

h1{
text-align:center;
margin-bottom:30px;
}

.value-panel{
background:#1a1d26;
padding:25px;
border-radius:12px;
text-align:center;
margin-bottom:25px;
}

.current-value{
font-size:64px;
font-weight:600;
}

.chart-box{
background:#1a1d26;
padding:20px;
border-radius:12px;
}

</style>
</head>

<body>

<div class="container">

<h1>Potentiometer Monitor</h1>

<div class="value-panel">
<div class="current-value" id="currentValue">--</div>
</div>

<div class="chart-box">
<canvas id="chart"></canvas>
</div>

</div>

<script>

let chart
let windowSize = 40

async function loadData(){

let res = await fetch("/data?t="+Date.now())
let data = await res.json()

if(!data || data.length==0) return

update(data)

}

function update(data){

let values=data.map(d=>d.v)

let lastValue=values[values.length-1]

document.getElementById("currentValue").innerText=lastValue

let start=parseInt(data[0].t)

let labels=data.map(d=>((parseInt(d.t)-start)/1000).toFixed(1))

if(!chart){

chart=new Chart(document.getElementById("chart"),{
type:"line",
data:{
labels:labels,
datasets:[{
data:values,
borderWidth:2,
tension:0.25,
pointRadius:0
}]
},
options:{
animation:false,
responsive:true,
plugins:{legend:{display:false}},
scales:{
y:{
min:0,
max:4095
},
x:{
grid:{display:false}
}
}
}
})

return
}

chart.data.labels = labels
chart.data.datasets[0].data = values

chart.update()

}

loadData()

setInterval(loadData,400)

</script>

</body>
</html>
)rawliteral";
}

void handleRoot()
{
    server.send(200,"text/html",getHTML());
}

void setup()
{
    Serial.begin(115200);

    SPIFFS.begin(true);

    if(!SPIFFS.exists(FILE_PATH))
    {
        File f = SPIFFS.open(FILE_PATH, FILE_WRITE);
        f.close();
    }

    WiFi.softAP(ssid,password);
    WiFi.softAPConfig(local_ip,gateway,subnet);

    server.on("/",handleRoot);
    server.on("/data",handleData);

    server.begin();
}

void loop()
{
    server.handleClient();

    if(millis()-lastRead >= 200)
    {
        lastRead = millis();

        int value = analogRead(POT_PIN);

        addValue(value);
    }

    if(millis()-lastFileWrite >= 5000)
    {
        lastFileWrite = millis();

        int value = analogRead(POT_PIN);

        writeFile(value);
    }
}