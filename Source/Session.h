#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace zion {
constexpr int trackCount = 8;
constexpr double pi = 3.14159265358979323846;
constexpr double maxTakeSeconds = 300.0;
constexpr int maxNotes = 8192;
enum class Kind { audio, midi };
struct Note { int pitch=60; float velocity=.8f; double start=0, length=.25; };
struct Track {
    Kind kind=Kind::audio;
    std::string name;
    std::vector<float> left, right;
    std::vector<Note> notes;
    std::vector<float> peaks;
    double rate=48000, offset=0;
    float gain=1, pan=0;
    bool mute=false, solo=false;
    double duration() const {
        if (kind==Kind::audio) return rate>0 ? left.size()/rate : 0;
        double end=0; for(const auto& n:notes) end=std::max(end,n.start+n.length); return end;
    }
    bool empty() const { return left.empty() && notes.empty(); }
    void clear() { left.clear(); right.clear(); notes.clear(); peaks.clear(); offset=0; }
    void makePeaks() {
        peaks.clear(); if(left.empty()) return;
        const size_t count=std::min<size_t>(768,left.size()); peaks.resize(count);
        for(size_t i=0;i<count;++i) {
            float peak=0;
            for(size_t j=i*left.size()/count; j<(i+1)*left.size()/count; ++j)
                peak=std::max(peak,std::max(std::abs(left[j]),right.empty()?0.f:std::abs(right[j])));
            peaks[i]=peak;
        }
    }
};
struct Voice { bool down=false; double phase=0, start=0; float velocity=0; };

class Session {
public:
    std::array<Track,trackCount> tracks;
    std::array<Voice,128> voices{};
    double sampleRate=48000, position=0;
    bool playing=false, recording=false, takeFull=false;
    int armed=-1, selected=0;
    float master=.8f, peakL=0, peakR=0;
    std::array<float,trackCount> trackPeak{};
    double tempo=120; bool metronome=false;
    double recordStart=0, recordRate=48000;
    std::vector<float> take;
    std::vector<Note> midiTake;
    size_t written=0;
    std::array<Voice,128> held{};
    Session() {
        for(int i=0;i<trackCount;++i) {
            tracks[i].kind=i<4?Kind::audio:Kind::midi;
            tracks[i].name=(i<4?"Audio ":"Instrument ")+std::to_string(i<4?i+1:i-3);
        }
    }
    double end() const {
        double e=0; for(const auto& t:tracks) if(!t.empty()) e=std::max(e,t.offset+t.duration()); return e;
    }
    void seek(double s) { if(!recording) position=std::clamp(s,0.0,6000.0); }
    void select(int i) { if(!recording && i>=0 && i<trackCount) { selected=i; voices={}; } }
    bool startRecording(int index, bool hasInput) {
        if(recording || index<0 || index>=trackCount || !tracks[index].empty() || sampleRate<=0) return false;
        if(tracks[index].kind==Kind::audio && !hasInput) return false;
        armed=index; selected=index; recordStart=position; recordRate=sampleRate; written=0; takeFull=false;
        take.clear(); midiTake.clear(); held={}; voices={};
        if(tracks[index].kind==Kind::audio) take.resize(static_cast<size_t>(std::min(recordRate*maxTakeSeconds,24000000.0)));
        else midiTake.reserve(maxNotes);
        recording=playing=true; return true;
    }
    void finishHeld(int p) {
        auto& h=held[static_cast<size_t>(p)];
        if(h.down && midiTake.size()<maxNotes) {
            midiTake.push_back({p,h.velocity,h.start,std::max(.01,position-recordStart-h.start)});
        }
        h={};
    }
    int finishRecording() {
        if(!recording) return -1;
        const int index=armed; auto& t=tracks[index];
        if(t.kind==Kind::audio) {
            take.resize(written); t.left=std::move(take); t.right.clear(); t.rate=recordRate; t.makePeaks();
        } else {
            for(int p=0;p<128;++p) finishHeld(p);
            t.notes=std::move(midiTake);
        }
        t.offset=recordStart; recording=playing=takeFull=false; armed=-1; voices={}; return index;
    }
    void midi(int pitch,float velocity,bool on) {
        if(pitch<0 || pitch>=128 || tracks[selected].kind!=Kind::midi) return;
        auto& v=voices[static_cast<size_t>(pitch)];
        if(on && velocity>0) v={true,0,0,std::clamp(velocity,0.f,1.f)}; else v={};
        if(recording && armed==selected && tracks[armed].kind==Kind::midi && !takeFull) {
            finishHeld(pitch);
            if(on && velocity>0) held[static_cast<size_t>(pitch)]={true,0,position-recordStart,velocity};
            if(midiTake.size()>=maxNotes) takeFull=true;
        }
    }
    static float interpolation(const std::vector<float>& samples,double at) {
        if(at<0 || at>=samples.size()) return 0;
        auto i=static_cast<size_t>(at); auto j=std::min(i+1,samples.size()-1);
        return samples[i]+(samples[j]-samples[i])*static_cast<float>(at-i);
    }
    static float tone(int pitch,double t,float velocity,double length) {
        if(t<0 || t>=length) return 0;
        const double freq=440*std::pow(2.0,(pitch-69)/12.0);
        const double env=std::min({1.0,t/.008,(length-t)/.025});
        const double phase=2*pi*freq*t;
        return static_cast<float>(.12*velocity*env*(std::sin(phase)+.22*std::sin(2*phase)));
    }
    void render(const float* input,float* outL,float* outR,int frames) {
        if(frames<=0 || !outL || sampleRate<=0) return;
        const bool stereo=outR && outR!=outL;
        constexpr int maxBlock=4096;
        if(frames>maxBlock) {
            for(int offset=0;offset<frames;offset+=maxBlock)
                render(input?input+offset:nullptr,outL+offset,stereo?outR+offset:nullptr,std::min(maxBlock,frames-offset));
            return;
        }
        std::array<float,maxBlock> busL{},busR{};
        trackPeak.fill(0);
        if(recording) {
            if(tracks[armed].kind==Kind::audio) {
                for(int i=0;i<frames && written<take.size();++i) take[written++]=input?input[i]:0.f;
                if(written>=take.size()) takeFull=true;
            } else if(position-recordStart+frames/sampleRate>=maxTakeSeconds) takeFull=true;
        }
        std::fill_n(outL,frames,0.f); if(stereo) std::fill_n(outR,frames,0.f);
        const bool anySolo=std::any_of(tracks.begin(),tracks.end(),[](auto& t){return t.solo;});
        const double endTime=playing && !recording?end():0;
        for(int k=0;k<trackCount;++k) {
            auto& t=tracks[k]; if(t.mute || (anySolo&&!t.solo)) continue;
            std::fill_n(busL.data(),frames,0.f);std::fill_n(busR.data(),frames,0.f);
            const float l=t.gain*(1-std::max(0.f,t.pan)), r=t.gain*(1+std::min(0.f,t.pan));
            if(playing && !t.empty()) {
                if(t.kind==Kind::audio) {
                    double at=(position-t.offset)*t.rate, step=t.rate/sampleRate;
                    for(int i=0;i<frames;++i,at+=step) {
                        const float a=interpolation(t.left,at), b=t.right.empty()?a:interpolation(t.right,at);
                        busL[i]+=a*l;busR[i]+=b*r;
                    }
                } else {
                    for(const auto& n:t.notes) {
                        double begin=t.offset+n.start, finish=begin+n.length;
                        if(finish<=position || begin>=position+frames/sampleRate) continue;
                        int first=std::max(0,static_cast<int>(std::ceil(std::clamp((begin-position)*sampleRate,0.0,static_cast<double>(frames)))));
                        int last=std::min(frames,static_cast<int>(std::ceil(std::clamp((finish-position)*sampleRate,0.0,static_cast<double>(frames)))));
                        const double omega=2*pi*440*std::pow(2.0,(n.pitch-69)/12.0);
                        for(int i=first;i<last;++i) {
                            double local=position+i/sampleRate-begin;
                            double env=std::max(0.0,std::min({1.0,local/.008,(n.length-local)/.025}));
                            double phase=omega*local;
                            float x=static_cast<float>(.12*n.velocity*env*(std::sin(phase)+.22*std::sin(2*phase)));
                            busL[i]+=x*l;busR[i]+=x*r;
                        }
                    }
                }
            }
            if(k==selected && t.kind==Kind::midi) {
                for(int p=0;p<128;++p) {
                    auto& v=voices[static_cast<size_t>(p)]; if(!v.down) continue;
                    double step=2*pi*440*std::pow(2.0,(p-69)/12.0)/sampleRate;
                    for(int i=0;i<frames;++i) {
                        float x=static_cast<float>(.12*v.velocity*(std::sin(v.phase)+.22*std::sin(2*v.phase)));
                        busL[i]+=x*l;busR[i]+=x*r;
                        v.phase+=step; if(v.phase>=2*pi) v.phase-=2*pi;
                    }
                }
            }
            for(int i=0;i<frames;++i) {
                trackPeak[k]=std::max(trackPeak[k],std::max(std::abs(busL[i]),std::abs(busR[i])));
                outL[i]+=stereo?busL[i]:(busL[i]+busR[i])*.5f;
                if(stereo)outR[i]+=busR[i];
            }
        }
        if(playing && metronome) {
            const double beat=60.0/tempo;
            for(int i=0;i<frames;++i) {
                double at=position+i/sampleRate, within=std::fmod(at,beat);
                if(within<.035) {
                    double hz=static_cast<long long>(at/beat)%4==0?1500:1000;
                    float tick=static_cast<float>(.12*std::sin(2*pi*hz*within)*(1-within/.035));
                    outL[i]+=tick;if(stereo)outR[i]+=tick;
                }
            }
        }
        peakL=peakR=0;
        for(int i=0;i<frames;++i) {
            outL[i]*=master; peakL=std::max(peakL,std::abs(outL[i])); outL[i]=std::clamp(outL[i],-1.f,1.f);
            if(stereo) {outR[i]*=master; peakR=std::max(peakR,std::abs(outR[i]));outR[i]=std::clamp(outR[i],-1.f,1.f);}
        }
        if(!stereo) peakR=peakL;
        if(playing) {
            position+=frames/sampleRate;
            if(!recording && position>=endTime) {position=endTime;playing=false;}
        }
    }
};
}
