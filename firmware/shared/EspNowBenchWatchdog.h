#pragma once
// Commissioning only. A CPU reset is not a hardware emergency stop.
#if WQ_ESPNOW_DRYRUN || WQ_ESPNOW_FLOW
#include <esp_task_wdt.h>
namespace wq {
inline void benchWatchdogHalt(const char* stage,esp_err_t rc){
    Serial.printf("DRY WATCHDOG ERROR %s %s; halted\n",stage,esp_err_to_name(rc));
    while(true)delay(1000);
}
inline void benchWatchdogBegin(){
    esp_err_t rc=esp_task_wdt_init(3,true);
    if(rc!=ESP_OK)benchWatchdogHalt("init",rc);
    rc=esp_task_wdt_status(nullptr);
    if(rc==ESP_ERR_NOT_FOUND)rc=esp_task_wdt_add(nullptr);
    if(rc!=ESP_OK)benchWatchdogHalt("subscribe",rc);
    Serial.println("DRY WATCHDOG READY timeout_s=3 panic=1");
}
inline void benchWatchdogTick(Outputs* outputs=nullptr){
    esp_err_t rc=esp_task_wdt_reset();
    if(rc!=ESP_OK){if(outputs)outputs->stop();benchWatchdogHalt("feed",rc);}
    delay(1);
}
}
#endif
