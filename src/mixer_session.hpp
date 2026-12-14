#pragma once
#include <windows.h>
#include <cmath>

namespace fm {
// One lease per Windows session instance. Don't infer ownership from a low
// volume, and never write either field back if another owner changed it.
struct MixerSession {
    float original=0, written=0;
    BOOL muted=FALSE, last_mute=FALSE;
    bool captured=false, volume_owned=false, mute_owned=false;
    static bool same(float a,float b){return std::fabs(a-b)<0.0001f;}

    template<class Volume>
    bool apply(Volume* v,float target,bool unmute){
        float current;
        BOOL mute;
        if(FAILED(v->GetMasterVolume(&current)) || FAILED(v->GetMute(&mute)))return false;
        if(!captured){
            original=current; muted=mute;
            captured=true;
        }
        // Spotify-reliability fork: a level this low is the one the mod itself uses while it records
        // Spotify (-66 dB), left behind by a game that crashed or closed before it could put it back.
        // Windows remembers it, so Spotify stayed silent even outside the game. Never restore to it.
        if(original>0.f && original<0.002f)original=1.f;
        // Remember an intervening Windows mixer change as the new baseline.
        if(volume_owned && !same(current,written)){original=current;volume_owned=false;}
        if(mute_owned && mute!=last_mute){muted=mute;mute_owned=false;}
        bool changed=false;
        if(!same(current,target)){
            if(!volume_owned)original=current;
            if(FAILED(v->SetMasterVolume(target,nullptr)))return false;
            written=target; volume_owned=true; changed=true;
        }
        if(unmute && mute && SUCCEEDED(v->SetMute(FALSE,nullptr))){
            muted=mute; last_mute=FALSE; mute_owned=true;
        }
        return changed;
    }

    template<class Volume>
    void restore(Volume* v){
        BOOL mute; float current;
        // Restore mute first to avoid a burst from a previously muted app.
        if(mute_owned && SUCCEEDED(v->GetMute(&mute)) && mute==last_mute)
            v->SetMute(muted,nullptr);
        if(volume_owned && SUCCEEDED(v->GetMasterVolume(&current)) && same(current,written))
            v->SetMasterVolume(original,nullptr);
        *this={};
    }
};
} // namespace fm
