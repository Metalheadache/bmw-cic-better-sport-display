/* Adapted from josemalm32/cic-live-monitor, see licenses/Live-Monitor-NOTICE.txt. */
#include "n57/diag.h"
const N57Definition n57_definition[N57_SIGNALS] = {
 {"RPM","rpm",0,10000,2000}, {"Refrigerante","C",-50,150,5000},
 {"Aceite","C",-50,180,5000}, {"Admision absoluta","hPa",100,4500,2000},
 {"Atmosferica","hPa",400,1200,5000}, {"Par motor","Nm",-300,1000,2000},
 {"Turbo objetivo abs.","hPa",100,4500,2000}, {"Rail","bar",0,2500,2000},
 {"Rail objetivo","bar",0,2500,2000}, {"Admision","C",-50,150,5000},
 {"Caudal aire","g/s",0,600,2000}, {"Inyeccion","mg/ciclo",0,200,2000},
 {"Escape","C",-50,1100,5000}, {"Entrada DPF","C",-50,1100,5000},
 {"Diferencial DPF","hPa",-20,1000,15000}, {"Hollin","g",0,200,15000},
 {"Ceniza","g",0,500,15000}, {"Regenerando","",0,1,15000},
 {"Desde regeneracion","km",0,50000,15000}, {"Acelerador","%",0,100,2000},
 {"Correccion 1","mg/ciclo",-20,20,2000}, {"Correccion 2","mg/ciclo",-20,20,2000},
 {"Correccion 3","mg/ciclo",-20,20,2000}, {"Correccion 4","mg/ciclo",-20,20,2000},
 {"Correccion 5","mg/ciclo",-20,20,2000}, {"Correccion 6","mg/ciclo",-20,20,2000},
 {"Avance encendido","deg",-40,70,2000}, {"Lambda banco 1","",0,16,2000},
 {"Lambda banco 2","",0,16,2000}, {"Mariposa","%",-5,110,2000},
 {"Wastegate","%",0,100,2000}, {"Baja presion gasolina","bar",0,12,2000},
 {"Turbo relativo","bar",-1,4,2000}, {"Potencia estimada","kW",-200,600,2000},
 {"Diferencial DPF filtrado","hPa",-20,1000,15000}, {"Diferencial DPF sin corregir","hPa",-20,1000,15000},
 {"Bateria","V",0,30,15000}
};
