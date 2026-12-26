#pragma once
namespace Fluxy {
// Only an acknowledged pause may stop the current core. Never overlap RPCs.
struct ProfileSwitch {
    enum Phase { Idle, Pausing, Starting, Probing, Held };
    enum Action { None, Pause, Start, Resume, Connected, Restored, Hold, Stop };
    Phase phase=Idle;
    int previous=-1, target=-1;
    bool restoring=false, cancelling=false;
    Action begin(int current,int next) {
        if(phase!=Idle || current<0 || next<0 || current==next)return None;
        previous=current;target=next;restoring=cancelling=false;
        phase=Pausing;return Pause;
    }
    Action paused() {
        if(phase!=Pausing)return None;
        phase=Starting;return Start;
    }
    Action failed(){
        if(phase==Idle || phase==Held)return None;
        if(cancelling){phase=Idle;return Stop;}
        if(restoring || phase==Pausing){phase=Held;return Hold;}
        restoring=true;target=previous;phase=Pausing;return Pause;
    }
    Action started(int running) {
        if(phase!=Starting)return None;
        if(cancelling || running!=target)return failed();
        phase=Probing;return Resume;
    }
    Action ready() {
        if(phase!=Probing)return None;
        phase=Idle;return restoring?Restored:Connected;
    }
    Action cancel() {
        cancelling=true;
        if(phase==Starting)return None;
        phase=Idle;return Stop;
    }
};
}
