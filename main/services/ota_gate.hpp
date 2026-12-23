#pragma once
#include <cstdint>
// Pure gate logic. All accesses to a shared gate must be serialized externally.
struct ota_window_t {
    bool available, open, busy;
    uint32_t code;
    unsigned seconds, progress;
    unsigned capacity;
};
class OtaGate {
    uint32_t code_=0;
    uint64_t expiry_=0;
    unsigned failures_=0, progress_=0;
    bool busy_=false;
public:
    static constexpr uint64_t window_ms=180000;
    bool open(uint64_t now) const { return !busy_ && code_ && now<expiry_; }
    bool busy() const { return busy_; }
    void toggle(uint64_t now,uint32_t random) {
        if(busy_)return;
        if(open(now)) { code_=0; expiry_=0; return; }
        code_=10000000+random%90000000; expiry_=now+window_ms; failures_=0;
    }
    bool begin(uint64_t now,uint32_t submitted) {
        if(!open(now))return false;
        if(submitted!=code_) {
            if(++failures_>=5) { code_=0; expiry_=0; }
            return false;
        }
        code_=0; expiry_=0; busy_=true; progress_=0; return true;
    }
    void set_progress(unsigned p) { if(busy_)progress_=p>100?100:p; }
    void finish_failure() { busy_=false; progress_=0; }
    ota_window_t snapshot(uint64_t now,unsigned capacity) const {
        bool active=open(now);
        return {capacity>0,active,busy_,active?code_:0,
                active?static_cast<unsigned>((expiry_-now+999)/1000):0,progress_,capacity};
    }
};
// Physical AppTask/UI API. Never expose the code through JSON.
void ota_toggle_unlock();
ota_window_t ota_window();
