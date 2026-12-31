#include "../Source/Session.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
using namespace zion;
int main() {
    Session s; s.sampleRate=100; s.master=1;
    float a[10]{}, b[10]{}, in[10]; std::fill_n(in,10,.3f);
    auto& t=s.tracks[0]; t.rate=100;t.left.assign(100,.2f);
    s.playing=true;s.render(nullptr,a,b,10); assert(std::abs(a[3]-.2)<.0001 && std::abs(s.position-.1)<.0001);assert(std::abs(s.trackPeak[0]-.2)<.0001);
    s.tracks[1].left.assign(100,.4f); s.tracks[1].rate=100;
    s.seek(0);s.render(nullptr,a,b,10);assert(std::abs(a[4]-.6)<.0001);
    t.pan=1; s.tracks[1].mute=true; s.seek(0);s.render(nullptr,a,b,10);assert(a[2]==0 && b[2]>.19);assert(s.trackPeak[1]==0);
    t.pan=0;s.tracks[1].mute=false;s.tracks[1].solo=true;s.seek(0);s.render(nullptr,a,b,10);assert(std::abs(a[3]-.4)<.0001);
    s.tracks[1].solo=false;s.seek(.5); assert(!s.startRecording(2,false));assert(s.startRecording(2,true));s.render(in,a,b,10);
    assert(s.finishRecording()==2);assert(s.tracks[2].left.size()==10 && std::abs(s.tracks[2].offset-.5)<.0001 && s.tracks[2].left[4]==.3f);
    assert(!s.startRecording(2,true));
    s.seek(1);assert(s.startRecording(4,false));s.midi(69,.8,true);s.render(nullptr,a,b,10);s.midi(69,0,false);assert(s.finishRecording()==4);
    assert(s.tracks[4].notes.size()==1 && std::abs(s.tracks[4].notes[0].length-.1)<.0001);
    s.sampleRate=48000;s.seek(1.01);s.playing=true;s.render(nullptr,a,b,10);assert(s.peakL>0);
    s.seek(1.09999);s.playing=true;s.render(nullptr,a,b,10);assert(!s.playing);
    assert(std::abs(Session::interpolation(std::vector<float>{0,1},.5)-.5)<.0001);
    Session click;click.sampleRate=48000;click.master=1;click.metronome=true;click.playing=true;
    click.tracks[0].left.assign(48000,0.f);click.render(nullptr,a,b,10);assert(click.peakL>0);
    click.metronome=false;click.seek(0);click.render(nullptr,a,b,10);assert(click.peakL==0);
    Session mono;mono.sampleRate=100;mono.master=1;mono.tracks[0].rate=100;
    mono.tracks[0].left.assign(10,.2);mono.tracks[0].right.assign(10,.4);mono.playing=true;
    mono.render(nullptr,a,nullptr,10);assert(std::abs(a[4]-.3)<.0001);
    Session live;live.sampleRate=48000;live.select(4);live.midi(60,1,true);live.midi(64,.8,true);
    live.render(nullptr,a,b,10);assert(live.peakL>0);live.midi(60,0,false);live.midi(64,0,false);
    live.render(nullptr,a,b,10);assert(live.peakL==0);
    std::cout<<"PASS: mix, transport, seek, pan, mute, solo, audio capture, MIDI capture/playback, resampling, end-of-playback, metronome, mono routing, live polyphony, per-track metering\n";
}
