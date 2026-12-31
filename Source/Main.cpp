#include <JuceHeader.h>
#include "Session.h"
#include <mutex>

namespace {
using namespace juce;
const Colour bg(0xff151619), panel(0xff25272c), line(0xff393c43), ink(0xffe7e9ef),
             dim(0xff9ca2ae), teal(0xff77b6ed), gold(0xffbca5f1), rose(0xffed697a);
const std::array<Colour,zion::trackCount> colours{Colour(0xff78b9e8),Colour(0xff65c9b3),Colour(0xffd7a36d),Colour(0xff89a2d6),
    Colour(0xffb6a0ea),Colour(0xff8db7af),Colour(0xffda92b3),Colour(0xffd3bf86)};
class StudioLook final : public LookAndFeel_V4 {
public:
    StudioLook() {
        setColour(PopupMenu::backgroundColourId,panel);
        setColour(PopupMenu::textColourId,ink);
        setColour(Slider::textBoxBackgroundColourId,Colour(0xff191b20));
        setColour(Slider::textBoxTextColourId,ink);
        setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
    }
    void drawButtonBackground(Graphics& g,Button& b,const Colour& base,bool over,bool down) override {
        auto r=b.getLocalBounds().toFloat().reduced(.5f);
        auto c=b.getToggleState()?b.findColour(TextButton::buttonOnColourId):base;
        if(over)c=c.brighter(.09f);if(down)c=c.darker(.12f);if(!b.isEnabled())c=c.withAlpha(.5f);
        g.setColour(c);g.fillRoundedRectangle(r,5);g.setColour(line.withAlpha(.8f));g.drawRoundedRectangle(r,5,.7f);
    }
    Font getTextButtonFont(TextButton&,int h) override {return Font(std::min(13.f,h*.48f),Font::plain);}
    void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float sliderPos,float minPos,float maxPos,
                          const Slider::SliderStyle style,Slider& s) override {
        if(style!=Slider::LinearVertical) {LookAndFeel_V4::drawLinearSlider(g,x,y,w,h,sliderPos,minPos,maxPos,style,s);return;}
        float centre=x+w*.5f;g.setColour(Colour(0xff111215));g.fillRoundedRectangle(centre-3,y+3,6.f,h-6.f,2.f);
        g.setColour(line);for(int j=0;j<=6;++j){float yy=y+6+j*(h-12.f)/6;g.drawHorizontalLine(roundToInt(yy),centre+8,centre+15);}
        float pos=std::clamp(sliderPos,static_cast<float>(y+8),static_cast<float>(y+h-8));
        Rectangle<float> thumb(centre-13,pos-8,26,16);
        g.setGradientFill(ColourGradient(Colour(0xffc8ccd3),thumb.getX(),thumb.getY(),Colour(0xff737983),thumb.getX(),thumb.getBottom(),false));
        g.fillRoundedRectangle(thumb,3);g.setColour(Colour(0xff30323a));g.drawRoundedRectangle(thumb,3,1);
        g.setColour(Colour(0xffedf0f5));g.drawHorizontalLine(roundToInt(pos),centre-9,centre+9);
    }
};
String clockText(double time) {
    int ms=static_cast<int>(std::max(0.0,time)*1000);
    return String(ms/60000).paddedLeft('0',2)+":"+String((ms/1000)%60).paddedLeft('0',2)+"."+String(ms%1000).paddedLeft('0',3);
}
bool writeWave(const File& f, double rate, int channels, const AudioBuffer<float>& buffer) {
    if(f.existsAsFile() && !f.deleteFile()) return false;
    auto stream=f.createOutputStream(); if(!stream) return false;
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> writer(wav.createWriterFor(stream.get(),rate,
        static_cast<unsigned int>(channels),24,{},0));
    if(!writer) return false;
    stream.release();
    return writer->writeFromAudioSampleBuffer(buffer,0,buffer.getNumSamples());
}

class Studio final : public Component, private AudioIODeviceCallback, private MidiInputCallback,
                     private MidiKeyboardState::Listener, private Timer {
    struct Strip {
        TextButton select, mute{"M"}, solo{"S"}, clear{"×"};
        Slider gain, pan;
    };
    struct ViewTrack {
        String name; zion::Kind kind{}; double start=0,duration=0;
        std::vector<float> peaks; std::vector<zion::Note> notes;
        bool empty=true;
    };
    StudioLook look;
    zion::Session session;
    std::mutex guard;
    AudioDeviceManager devices;
    AudioFormatManager formats;
    MidiKeyboardState keyboardState;
    MidiKeyboardComponent keyboard{keyboardState,MidiKeyboardComponent::horizontalKeyboard};
    std::array<Strip,zion::trackCount> strips;
    std::array<ViewTrack,zion::trackCount> view;
    TextButton mixerTab{"Mixer"}, keyboardTab{"Keys / MIDI"},
        play{"Play"}, stop{"Stop"}, record{"Record"}, rewind{"|<"},
        import{"Import audio / MIDI"}, saveMidi{"Save MIDI"}, bounce{"Mixdown WAV"}, settings{"Devices"}, saveProject{"Save project"}, openProject{"Open project"}, click{"Click"};
    Slider master, zoom, tempo;
    Label title, counter, status, masterLabel, zoomLabel;
    std::unique_ptr<FileChooser> chooser;
    bool ready=false, recordingView=false, playingView=false;
    int selectedView=0, dragged=-1;
    double dragInitial=0,dragSpan=1;
    double positionView=0,endView=0,recordStartView=0;
    float meterL=0,meterR=0;
    std::array<float,zion::trackCount> channelMeter{};
    bool showMixer=true;
    int mixerY=0;
    int headerHeight=100, trackHeight=48, leftWidth=264, rulerHeight=30;
    double span() const { return std::max(5.0,std::max(endView,positionView+1)/zoom.getValue()+4); }
    Rectangle<int> timeline() const { return {leftWidth,headerHeight,getWidth()-leftWidth-16,trackHeight*zion::trackCount+rulerHeight}; }
    float timeX(double seconds) const { auto a=timeline(); return a.getX()+static_cast<float>(seconds/span()*a.getWidth()); }
    void setStatus(const String& s) { status.setText(s,dontSendNotification); }
    void setupButton(TextButton& b) {
        addAndMakeVisible(b);b.setColour(TextButton::buttonColourId,Colour(0xff34373e));
        b.setColour(TextButton::buttonOnColourId,Colour(0xff35516e));b.setColour(TextButton::textColourOffId,ink);
        b.setColour(TextButton::textColourOnId,ink);
    }
    void styleSlider(Slider& s,double low,double high,double value,const String& suffix) {
        addAndMakeVisible(s);s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxRight,false,52,21);
        s.setRange(low,high,.01);s.setValue(value,dontSendNotification);s.setTextValueSuffix(suffix);
        s.setColour(Slider::trackColourId,teal);s.setColour(Slider::thumbColourId,ink);
        s.setColour(Slider::textBoxTextColourId,ink);s.setColour(Slider::textBoxOutlineColourId,line);
    }
    void startDevices() {
        const bool allowed=RuntimePermissions::isGranted(RuntimePermissions::recordAudio);
        auto error=devices.initialise(allowed?1:0,2,nullptr,true);
        if(error.isNotEmpty()) {setStatus("Audio device: "+error);return;}
        devices.addAudioCallback(this);devices.addMidiInputDeviceCallback({},this);
        for(auto& d:MidiInput::getAvailableDevices()) devices.setMidiInputDeviceEnabled(d.identifier,true);
        ready=true;setStatus(allowed?"Audio ready • Select an empty track to record • Shift-drag a clip to move it":"Playback ready • Enable microphone access in System Settings for audio capture");
    }
    void refresh() {
        std::lock_guard<std::mutex> lock(guard);
        selectedView=session.selected;positionView=session.position;endView=session.end();
        playingView=session.playing;recordingView=session.recording;recordStartView=session.recordStart;click.setToggleState(session.metronome,dontSendNotification);
        meterL=std::max(session.peakL,meterL*.82f);meterR=std::max(session.peakR,meterR*.82f);
        for(int i=0;i<zion::trackCount;++i) channelMeter[i]=std::max(session.trackPeak[i],channelMeter[i]*.82f);
        for(int i=0;i<zion::trackCount;++i) {
            auto& t=session.tracks[i];auto& v=view[i];v.name=String(t.name);v.kind=t.kind;
            v.start=t.offset;v.duration=t.duration();v.empty=t.empty();
            v.peaks=t.peaks;v.notes=t.notes;
            strips[i].select.setButtonText(v.name);
            strips[i].select.setToggleState(i==selectedView,dontSendNotification);
            strips[i].mute.setToggleState(t.mute,dontSendNotification);
            strips[i].solo.setToggleState(t.solo,dontSendNotification);
            strips[i].clear.setEnabled(!recordingView && !v.empty);
        }
    }
    void timerCallback() override {
        bool full=false; {std::lock_guard<std::mutex> lock(guard); full=session.takeFull;}
        if(full) finishTake();
        refresh();
        counter.setText(clockText(positionView),dontSendNotification);
        play.setButtonText(playingView?"Ⅱ  Pause":"▶  Play");play.setToggleState(playingView,dontSendNotification);
        record.setButtonText(recordingView?"■  Finish":"●  Record");
        record.setColour(TextButton::buttonColourId,recordingView?rose.darker(.35f):Colour(0xff34373e));
        import.setEnabled(!recordingView);bounce.setEnabled(!recordingView);saveMidi.setEnabled(!recordingView);
        settings.setEnabled(!recordingView);rewind.setEnabled(!recordingView);saveProject.setEnabled(!recordingView);openProject.setEnabled(!recordingView);
        repaint();
    }
    void audioDeviceAboutToStart(AudioIODevice* device) override {
        std::lock_guard<std::mutex> lock(guard);session.sampleRate=device->getCurrentSampleRate();
    }
    void audioDeviceStopped() override {
        std::lock_guard<std::mutex> lock(guard);session.playing=false;session.peakL=session.peakR=0;session.trackPeak.fill(0);
        if(session.recording) session.takeFull=true;
    }
    void audioDeviceIOCallbackWithContext(const float* const* in,int ins,float* const* out,int outs,int n,
                                          const AudioIODeviceCallbackContext&) override {
        std::unique_lock<std::mutex> lock(guard,std::try_to_lock);
        if(lock.owns_lock() && outs>0 && out[0]) {
            session.render(ins>0?in[0]:nullptr,out[0],outs>1?out[1]:nullptr,n);
            for(int c=2;c<outs;++c) if(out[c]) FloatVectorOperations::clear(out[c],n);
        } else for(int c=0;c<outs;++c) if(out[c]) FloatVectorOperations::clear(out[c],n);
    }
    void handleIncomingMidiMessage(MidiInput*,const MidiMessage& m) override {
        if(m.isNoteOnOrOff()) { std::lock_guard<std::mutex> lock(guard);session.midi(m.getNoteNumber(),m.getFloatVelocity(),m.isNoteOn()); }
        else if(m.isAllNotesOff() || m.isAllSoundOff()) {
            std::lock_guard<std::mutex> lock(guard);for(int p=0;p<128;++p)session.midi(p,0,false);
        }
    }
    void handleNoteOn(MidiKeyboardState*,int,int p,float v) override {
        std::lock_guard<std::mutex> lock(guard);session.midi(p,v,true);
    }
    void handleNoteOff(MidiKeyboardState*,int,int p,float) override {
        std::lock_guard<std::mutex> lock(guard);session.midi(p,0,false);
    }
    void finishTake() {
        AudioBuffer<float> data; double rate=0; int index=-1;
        {
            std::lock_guard<std::mutex> lock(guard);
            index=session.finishRecording();
            if(index>=0) {
                auto& t=session.tracks[index];
                if(t.kind==zion::Kind::audio && !t.left.empty()) {
                    rate=t.rate;data.setSize(1,static_cast<int>(t.left.size()));
                    data.copyFrom(0,0,t.left.data(),data.getNumSamples());
                }
            }
        }
        if(index<0) return;
        if(rate>0) {
            auto folder=File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Zion Studio Recordings");
            if(folder.createDirectory().wasOk()) {
                auto f=folder.getNonexistentChildFile("Take-"+Time::getCurrentTime().formatted("%Y%m%d-%H%M%S"),".wav",false);
                if(writeWave(f,rate,1,data)) {setStatus("Recorded to "+f.getFullPathName());return;}
            }
            setStatus("Take in memory • auto-save failed; use Mixdown WAV to preserve it.");
        } else setStatus("MIDI take captured • use Save MIDI to preserve it.");
    }
    void beginTake() {
        bool active;{std::lock_guard<std::mutex> lock(guard);active=session.recording;}
        if(active) {finishTake();return;}
        if(!ready || devices.getCurrentAudioDevice()==nullptr) {setStatus("Configure an audio output device first.");return;}
        bool hasInput=devices.getCurrentAudioDevice()->getActiveInputChannels().countNumberOfSetBits()>0;
        std::lock_guard<std::mutex> lock(guard);
        if(session.recording) return;
        if(session.startRecording(session.selected,hasInput)) setStatus("Recording • press Finish take or Stop to commit");
        else setStatus("Select an empty track; for audio, activate an input in Devices.");
    }
    void importFile() {
        int target;
        {std::lock_guard<std::mutex> lock(guard);target=session.selected;if(session.recording||!session.tracks[target].empty()) {
            setStatus("Select an empty track before importing.");return;}}
        chooser=std::make_unique<FileChooser>("Import an audio or MIDI file",File{},"*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.mid;*.midi");
        auto safe=Component::SafePointer<Studio>(this);
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe,target](const FileChooser& fc) {
            if(auto* self=safe.getComponent()) {auto f=fc.getResult();if(f.existsAsFile()) self->load(f,target);}
        });
    }
    void load(const File& f,int target) {
        zion::Track newTrack; newTrack.name=f.getFileNameWithoutExtension().toStdString();
        if(f.hasFileExtension("mid;midi")) {
            MidiFile mf; FileInputStream stream(f);
            if(!stream.openedOk() || !mf.readFrom(stream)) {setStatus("MIDI file could not be read.");return;}
            mf.convertTimestampTicksToSeconds();newTrack.kind=zion::Kind::midi;
            for(int tr=0;tr<mf.getNumTracks();++tr) {
                const auto* seq=mf.getTrack(tr);
                for(int j=0;j<seq->getNumEvents();++j) {
                    auto* event=seq->getEventPointer(j);
                    if(event->message.isNoteOn() && event->noteOffObject!=nullptr && newTrack.notes.size()<zion::maxNotes) {
                        auto& m=event->message; double s=std::max(0.0,m.getTimeStamp()),e=event->noteOffObject->message.getTimeStamp();
                        if(std::isfinite(s)&&std::isfinite(e)&&s<600&&e<=600)
                            newTrack.notes.push_back({m.getNoteNumber(),m.getFloatVelocity(),s,std::max(.01,e-s)});
                    }
                }
            }
            if(newTrack.notes.empty()) {setStatus("No supported paired MIDI notes found.");return;}
        } else {
            std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(f));
            if(!reader || reader->lengthInSamples<=0 || reader->lengthInSamples>24000000 ||
               reader->sampleRate<=0 || reader->numChannels==0) {setStatus("Unsupported file or over 24 million samples.");return;}
            const int n=static_cast<int>(reader->lengthInSamples);
            const auto channels=std::min(2,static_cast<int>(reader->numChannels));
            AudioBuffer<float> buffer(channels,n);
            if(!reader->read(&buffer,0,n,0,true,channels>1)) {setStatus("Audio decode failed.");return;}
            newTrack.kind=zion::Kind::audio;newTrack.rate=reader->sampleRate;
            newTrack.left.assign(buffer.getReadPointer(0),buffer.getReadPointer(0)+n);
            if(channels>1) newTrack.right.assign(buffer.getReadPointer(1),buffer.getReadPointer(1)+n);
            newTrack.makePeaks();
        }
        {
            std::lock_guard<std::mutex> lock(guard);
            if(session.recording||!session.tracks[target].empty()) {setStatus("Target track changed; import cancelled.");return;}
            auto& t=session.tracks[target];newTrack.gain=t.gain;newTrack.pan=t.pan;newTrack.mute=t.mute;newTrack.solo=t.solo;
            t=std::move(newTrack);session.select(target);
        }
        setStatus("Imported "+f.getFileName()+" at 00:00.000");
    }
    void exportMidi() {
        int selected; {std::lock_guard<std::mutex> lock(guard);selected=session.selected;
            if(session.tracks[selected].kind!=zion::Kind::midi||session.tracks[selected].empty()){setStatus("Select a MIDI track containing notes.");return;}}
        chooser=std::make_unique<FileChooser>("Save selected MIDI track",File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Zion Take.mid"),"*.mid");
        auto safe=Component::SafePointer<Studio>(this);
        chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,[safe,selected](const FileChooser& fc){
            if(auto* self=safe.getComponent()) {auto f=fc.getResult();if(f==File{})return;f=f.withFileExtension(".mid");
                MidiMessageSequence seq;
                {std::lock_guard<std::mutex> lock(self->guard);auto& t=self->session.tracks[selected];
                    const double ticksPerSecond=self->session.tempo*8;
                    auto tempoEvent=MidiMessage::tempoMetaEvent(static_cast<int>(60000000/self->session.tempo));tempoEvent.setTimeStamp(0);seq.addEvent(tempoEvent);
                    for(auto& n:t.notes) {
                        auto on=MidiMessage::noteOn(1,n.pitch,n.velocity),off=MidiMessage::noteOff(1,n.pitch);
                        on.setTimeStamp((t.offset+n.start)*ticksPerSecond);off.setTimeStamp((t.offset+n.start+n.length)*ticksPerSecond);
                        seq.addEvent(on);seq.addEvent(off);
                    }}
                seq.updateMatchedPairs();MidiFile mf;mf.setTicksPerQuarterNote(480);mf.addTrack(seq);
                bool ok=false;if(!f.existsAsFile()||f.deleteFile()) {FileOutputStream stream(f);ok=stream.openedOk()&&mf.writeTo(stream);}
                self->setStatus(ok?"Saved MIDI to "+f.getFullPathName():"MIDI export failed.");
            }
        });
    }
    void mixdown() {
        chooser=std::make_unique<FileChooser>("Export stereo WAV",File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Zion Mix.wav"),"*.wav");
        auto safe=Component::SafePointer<Studio>(this);
        chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,[safe](const FileChooser& fc){
            if(auto* self=safe.getComponent()) {auto f=fc.getResult();if(f!=File{})self->renderFile(f.withFileExtension(".wav"));}
        });
    }
    void renderFile(const File& f) {
        zion::Session copy;
        {std::lock_guard<std::mutex> lock(guard);if(session.recording)return;session.playing=false;copy.tracks=session.tracks;copy.master=session.master;}
        copy.sampleRate=48000; copy.playing=true;
        const auto total=static_cast<int64>(std::ceil(copy.end()*copy.sampleRate));
        if(total<=0 || total>48000*600LL) {setStatus("Mixdown requires a nonempty session of at most 10 minutes.");return;}
        if(f.existsAsFile()&&!f.deleteFile()) {setStatus("Cannot overwrite destination.");return;}
        auto stream=f.createOutputStream();if(!stream){setStatus("Cannot open destination.");return;}
        WavAudioFormat wav;std::unique_ptr<AudioFormatWriter> writer(wav.createWriterFor(stream.get(),48000,2,24,{},0));
        if(!writer){setStatus("WAV writer failed.");return;}stream.release();
        AudioBuffer<float> buffer(2,4096);bool ok=true;
        for(int64 offset=0;offset<total;offset+=4096) {
            int n=static_cast<int>(std::min<int64>(4096,total-offset)); copy.render(nullptr,buffer.getWritePointer(0),buffer.getWritePointer(1),n);
            if(!writer->writeFromAudioSampleBuffer(buffer,0,n)){ok=false;break;}
        }
        writer.reset();setStatus(ok?"Exported 48 kHz / 24-bit stereo: "+f.getFullPathName():"Mixdown write failed.");
    }
    void projectChooser(bool save) {
        chooser=std::make_unique<FileChooser>(save?"Save Zion project":"Open Zion project",
            File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Session.zion"),"*.zion");
        auto safe=Component::SafePointer<Studio>(this);
        chooser->launchAsync((save?FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode)
            |FileBrowserComponent::canSelectFiles,[safe,save](const FileChooser& fc){
            if(auto* self=safe.getComponent()) {
                auto f=fc.getResult();if(f==File{})return;
                if(save) self->storeProject(f.withFileExtension(".zion"));
                else AlertWindow::showOkCancelBox(AlertWindow::WarningIcon,"Open project?","Replace the current session? Save your changes first.","Open","Cancel",self,
                    ModalCallbackFunction::create([safe,f](int answer){if(auto* p=safe.getComponent();p&&answer)p->readProject(f);}));
            }
        });
    }
    void storeProject(const File& f) {
        zion::Session snapshot;
        {std::lock_guard<std::mutex> lock(guard);if(session.recording)return;session.playing=false;
            snapshot.tracks=session.tracks;snapshot.master=session.master;snapshot.position=session.position;snapshot.tempo=session.tempo;snapshot.metronome=session.metronome;}
        TemporaryFile temp(f);bool ok=true;
        {
            FileOutputStream out(temp.getFile()); if(!out.openedOk()){setStatus("Could not create project.");return;}
            ok=out.writeInt(0x5a494f4e)&&out.writeInt(2)&&out.writeFloat(snapshot.master)&&out.writeDouble(snapshot.position)&&out.writeDouble(snapshot.tempo)&&out.writeBool(snapshot.metronome);
            for(auto& t:snapshot.tracks) {
                ok=ok&&out.writeString(String(t.name))&&out.writeInt(t.kind==zion::Kind::audio?0:1)
                    &&out.writeDouble(t.rate)&&out.writeDouble(t.offset)&&out.writeFloat(t.gain)&&out.writeFloat(t.pan)
                    &&out.writeBool(t.mute)&&out.writeBool(t.solo);
                for(auto* v:{&t.left,&t.right}) {
                    ok=ok&&out.writeInt(static_cast<int>(v->size()));
                    if(!v->empty())ok=ok&&out.write(v->data(),v->size()*sizeof(float));
                }
                ok=ok&&out.writeInt(static_cast<int>(t.notes.size()));
                for(auto& n:t.notes)ok=ok&&out.writeInt(n.pitch)&&out.writeFloat(n.velocity)&&out.writeDouble(n.start)&&out.writeDouble(n.length);
            }
            out.flush();
        }
        ok=ok&&temp.overwriteTargetFileWithTemporary();
        setStatus(ok?"Project saved: "+f.getFullPathName():"Project save failed.");
    }
    void readProject(const File& f) {
        zion::Session loaded;FileInputStream in(f);
        auto fail=[this]{setStatus("Invalid or unsupported Zion project; existing session kept.");};
        if(!in.openedOk()||in.readInt()!=0x5a494f4e||in.readInt()!=2){fail();return;}
        loaded.master=in.readFloat();loaded.position=in.readDouble();loaded.tempo=in.readDouble();loaded.metronome=in.readBool();
        auto sane=[](double x,double lo,double hi){return std::isfinite(x)&&x>=lo&&x<=hi;};
        if(!sane(loaded.master,0,1.5)||!sane(loaded.position,0,6000)||!sane(loaded.tempo,40,240)){fail();return;}
        for(auto& t:loaded.tracks) {
            t.name=in.readString().toStdString();int kind=in.readInt();t.kind=kind==0?zion::Kind::audio:zion::Kind::midi;
            t.rate=in.readDouble();t.offset=in.readDouble();t.gain=in.readFloat();t.pan=in.readFloat();t.mute=in.readBool();t.solo=in.readBool();
            if(kind<0||kind>1||!sane(t.rate,1,384000)||!sane(t.offset,0,6000)||!sane(t.gain,0,1.5)||!sane(t.pan,-1,1)){fail();return;}
            for(auto* v:{&t.left,&t.right}) {
                int n=in.readInt();if(n<0||n>24000000||in.getTotalLength()-in.getPosition()<static_cast<int64>(n)*static_cast<int64>(sizeof(float))){fail();return;}
                v->resize(static_cast<size_t>(n));if(n>0&&in.read(v->data(),n*static_cast<int>(sizeof(float)))!=n*static_cast<int>(sizeof(float))){fail();return;}
            }
            if(!t.right.empty()&&t.left.size()!=t.right.size()){fail();return;}
            int count=in.readInt();if(count<0||count>zion::maxNotes){fail();return;}
            for(int i=0;i<count;++i) {
                zion::Note n{in.readInt(),in.readFloat(),in.readDouble(),in.readDouble()};
                if(n.pitch<0||n.pitch>127||!sane(n.velocity,0,1)||!sane(n.start,0,6000)||!sane(n.length,.001,6000)){fail();return;}
                t.notes.push_back(n);
            }
            if((kind==0&&!t.notes.empty())||(kind==1&&!t.left.empty())){fail();return;}
            t.makePeaks();
        }
        if(in.getPosition()!=in.getTotalLength()){fail();return;}
        {
            std::lock_guard<std::mutex> lock(guard);if(session.recording)return;
            loaded.sampleRate=session.sampleRate;session=std::move(loaded);
            master.setValue(session.master,dontSendNotification);tempo.setValue(session.tempo,dontSendNotification);
            for(int i=0;i<zion::trackCount;++i){strips[i].gain.setValue(session.tracks[i].gain,dontSendNotification);strips[i].pan.setValue(session.tracks[i].pan,dontSendNotification);}
        }
        setStatus("Opened "+f.getFileName());
    }
    void showDevices() {
        auto* component=new AudioDeviceSelectorComponent(devices,0,1,1,2,true,false,true,false);
        component->setSize(550,500);DialogWindow::LaunchOptions opts;opts.content.setOwned(component);
        opts.dialogTitle="Zion Studio • Audio / MIDI devices";opts.dialogBackgroundColour=panel;
        opts.escapeKeyTriggersCloseButton=true;opts.useNativeTitleBar=true;opts.resizable=true;opts.launchAsync();
    }
public:
    Studio() {
        setOpaque(true);setLookAndFeel(&look);formats.registerBasicFormats();
        title.setText("ZION  /  STUDIO",dontSendNotification);title.setFont(Font(19,Font::bold));title.setColour(Label::textColourId,ink);
        counter.setFont(Font(28,Font::plain));counter.setColour(Label::textColourId,teal);counter.setJustificationType(Justification::centred);
        status.setColour(Label::textColourId,dim);masterLabel.setText("Master",dontSendNotification);zoomLabel.setText("View",dontSendNotification);
        for(auto* l:{&title,&counter,&status,&masterLabel,&zoomLabel}){addAndMakeVisible(*l);if(l==&masterLabel||l==&zoomLabel)l->setColour(Label::textColourId,dim);}
        for(auto* b:{&rewind,&play,&stop,&record,&import,&saveMidi,&bounce,&settings,&saveProject,&openProject,&click,&mixerTab,&keyboardTab})setupButton(*b);
        styleSlider(master,0,1.5,.8,"");styleSlider(zoom,.5,2,1,"x");styleSlider(tempo,40,240,120," BPM");tempo.setRange(40,240,1);tempo.setTextBoxStyle(Slider::TextBoxRight,false,70,21);
        master.onValueChange=[this]{std::lock_guard<std::mutex> lock(guard);session.master=static_cast<float>(master.getValue());};
        zoom.onValueChange=[this]{repaint();};tempo.onValueChange=[this]{std::lock_guard<std::mutex> lock(guard);session.tempo=tempo.getValue();};click.onClick=[this]{std::lock_guard<std::mutex> lock(guard);session.metronome=!session.metronome;};
        rewind.onClick=[this]{std::lock_guard<std::mutex> lock(guard);session.seek(0);};
        play.onClick=[this]{std::lock_guard<std::mutex> lock(guard);if(!session.recording){if(!session.playing&&session.position>=session.end())session.seek(0);session.playing=!session.playing;}};
        stop.onClick=[this]{bool rec;{std::lock_guard<std::mutex> lock(guard);rec=session.recording;if(!rec){session.playing=false;session.voices={};}}if(rec)finishTake();};
        record.onClick=[this]{beginTake();};import.onClick=[this]{importFile();};saveMidi.onClick=[this]{exportMidi();};bounce.onClick=[this]{mixdown();};settings.onClick=[this]{showDevices();};saveProject.onClick=[this]{projectChooser(true);};openProject.onClick=[this]{projectChooser(false);};
        for(int i=0;i<zion::trackCount;++i) {
            auto& s=strips[i];s.select.setButtonText(String(i+1).paddedLeft('0',2)+"  "+(i<4?"Audio":"MIDI"));
            for(auto* b:{&s.select,&s.mute,&s.solo,&s.clear})setupButton(*b);
            styleSlider(s.gain,0,1.5,1,"");s.gain.setSliderStyle(Slider::LinearVertical);s.gain.setTextBoxStyle(Slider::TextBoxBelow,false,44,20);styleSlider(s.pan,-1,1,0,"");s.pan.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);s.pan.setTextBoxStyle(Slider::NoTextBox,false,0,0);
            s.mute.setColour(TextButton::buttonOnColourId,Colour(0xff87505b));s.solo.setColour(TextButton::buttonOnColourId,Colour(0xff856c35));
            s.select.onClick=[this,i]{std::lock_guard<std::mutex> lock(guard);session.select(i);};
            s.mute.onClick=[this,i]{std::lock_guard<std::mutex> lock(guard);session.tracks[i].mute=!session.tracks[i].mute;};
            s.solo.onClick=[this,i]{std::lock_guard<std::mutex> lock(guard);session.tracks[i].solo=!session.tracks[i].solo;};
            s.clear.onClick=[this,i]{auto safe=Component::SafePointer<Studio>(this);
                AlertWindow::showOkCancelBox(AlertWindow::WarningIcon,"Clear track?","Remove the clip from this session? This cannot be undone.","Clear","Cancel",this,
                    ModalCallbackFunction::create([safe,i](int answer){if(auto* self=safe.getComponent();self&&answer){
                        std::lock_guard<std::mutex> lock(self->guard);if(!self->session.recording)self->session.tracks[i].clear();}}));};
            s.gain.setTooltip("Track gain");s.pan.setTooltip("Track pan");
            s.gain.onValueChange=[this,i]{std::lock_guard<std::mutex> lock(guard);session.tracks[i].gain=static_cast<float>(strips[i].gain.getValue());};
            s.pan.onValueChange=[this,i]{std::lock_guard<std::mutex> lock(guard);session.tracks[i].pan=static_cast<float>(strips[i].pan.getValue());};
        }
        keyboardState.addListener(this);addAndMakeVisible(keyboard);keyboard.setAvailableRange(36,96);keyboard.setLowestVisibleKey(48);
        keyboard.setColour(MidiKeyboardComponent::keyDownOverlayColourId,teal);keyboard.setKeyWidth(21);
        mixerTab.setToggleState(true,dontSendNotification);mixerTab.onClick=[this]{showMixer=true;resized();repaint();};keyboardTab.onClick=[this]{showMixer=false;resized();repaint();};
        setSize(1380,900);refresh();startTimerHz(24);
        if(RuntimePermissions::isRequired(RuntimePermissions::recordAudio)&&!RuntimePermissions::isGranted(RuntimePermissions::recordAudio)) {
            auto safe=Component::SafePointer<Studio>(this);
            RuntimePermissions::request(RuntimePermissions::recordAudio,[safe](bool){if(auto* self=safe.getComponent())self->startDevices();});
        } else startDevices();
    }
    ~Studio() override {
        stopTimer();keyboardState.removeListener(this);devices.removeMidiInputDeviceCallback({},this);devices.removeAudioCallback(this);
        finishTake();devices.closeAudioDevice();setLookAndFeel(nullptr);
    }
    void resized() override {
        trackHeight=std::max(43,(getHeight()-380)/zion::trackCount);
        title.setBounds(15,10,195,34);counter.setBounds(210,7,170,42);
        rewind.setBounds(391,11,42,32);play.setBounds(439,11,84,32);stop.setBounds(529,11,56,32);record.setBounds(591,11,102,32);
        saveProject.setBounds(getWidth()-300,11,99,32);openProject.setBounds(getWidth()-195,11,99,32);settings.setBounds(getWidth()-90,11,76,32);
        import.setBounds(15,60,151,28);saveMidi.setBounds(172,60,92,28);bounce.setBounds(270,60,122,28);
        tempo.setBounds(411,60,115,28);click.setBounds(532,60,53,28);
        masterLabel.setBounds(600,60,54,28);master.setBounds(653,60,119,28);
        zoomLabel.setBounds(783,60,40,28);zoom.setBounds(824,60,100,28);
        for(int i=0;i<zion::trackCount;++i) {
            auto& s=strips[i];int y=headerHeight+rulerHeight+i*trackHeight;
            s.select.setBounds(30,y+7,130,trackHeight-14);s.mute.setBounds(166,y+9,24,trackHeight-18);
            s.solo.setBounds(194,y+9,24,trackHeight-18);s.clear.setBounds(222,y+9,25,trackHeight-18);
        }
        mixerY=headerHeight+rulerHeight+trackHeight*zion::trackCount;
        mixerTab.setBounds(15,mixerY+7,85,27);keyboardTab.setBounds(105,mixerY+7,112,27);
        mixerTab.setToggleState(showMixer,dontSendNotification);keyboardTab.setToggleState(!showMixer,dontSendNotification);
        int consoleY=mixerY+43,consoleH=std::max(100,getHeight()-consoleY-34);
        int cw=(getWidth()-24)/(zion::trackCount+1);
        for(int i=0;i<zion::trackCount;++i) {
            auto& strip=strips[i];int x=12+i*cw;
            strip.pan.setBounds(x+cw/2-20,consoleY+20,40,35);
            strip.gain.setBounds(x+cw/2-32,consoleY+62,64,std::max(40,consoleH-87));
            strip.gain.setVisible(showMixer);strip.pan.setVisible(showMixer);
        }
        keyboard.setVisible(!showMixer);keyboard.setBounds(15,consoleY+35,getWidth()-30,std::max(45,consoleH-45));
        status.setBounds(15,getHeight()-26,getWidth()-30,23);
    }
    void mouseDown(const MouseEvent& event) override {
        if(!timeline().contains(event.getPosition()) || recordingView) return;
        std::lock_guard<std::mutex> lock(guard);
        if(event.y>=headerHeight+rulerHeight) {
            int idx=std::clamp((event.y-headerHeight-rulerHeight)/trackHeight,0,zion::trackCount-1);
            session.select(idx);
            if(event.mods.isShiftDown()&&!session.tracks[idx].empty()) {
                dragged=idx;dragInitial=session.tracks[idx].offset;dragSpan=span();return;
            }
        }
        session.seek((event.x-timeline().getX())*span()/timeline().getWidth());
    }
    void mouseDrag(const MouseEvent& event) override {
        if(dragged<0)return;
        std::lock_guard<std::mutex> lock(guard);
        if(!session.recording)session.tracks[dragged].offset=std::clamp(dragInitial+event.getDistanceFromDragStartX()*dragSpan/timeline().getWidth(),0.0,6000.0);
    }
    void mouseUp(const MouseEvent&) override {dragged=-1;}
    void paint(Graphics& g) override {
        g.fillAll(bg);
        g.setGradientFill(ColourGradient(Colour(0xff2f3239),0,0,Colour(0xff202126),0,100,false));g.fillRect(0,0,getWidth(),headerHeight);
        g.setColour(Colour(0xff111316));g.fillRoundedRectangle(210.f,6.f,170.f,43.f,6.f);
        g.setColour(line);g.drawHorizontalLine(51,0.f,static_cast<float>(getWidth()));g.drawHorizontalLine(headerHeight-1,0.f,static_cast<float>(getWidth()));
        auto a=timeline();
        g.setColour(Colour(0xff1a1c20));g.fillRect(a);
        g.setColour(Colour(0xff292c32));g.fillRect(0,headerHeight,getWidth(),rulerHeight);
        g.setColour(dim);g.setFont(Font(12,Font::bold));g.drawText("TRACKS",15,headerHeight,235,rulerHeight,Justification::centredLeft);
        const double seconds=span();const double step=seconds>180?30:seconds>60?10:seconds>20?5:1;
        for(double t=0;t<=seconds;t+=step) {
            float x=timeX(t);g.setColour(line.withAlpha(.72f));g.drawVerticalLine(roundToInt(x),static_cast<float>(a.getY()),static_cast<float>(a.getBottom()));
            g.setColour(dim);g.setFont(11);g.drawText(clockText(t).substring(0,5),roundToInt(x)+5,a.getY(),56,rulerHeight,Justification::centredLeft);
        }
        for(int i=0;i<zion::trackCount;++i) {
            int y=headerHeight+rulerHeight+i*trackHeight;auto& v=view[i];auto c=colours[i];
            g.setColour(i==selectedView?Colour(0xff313946):Colour(0xff24262b));g.fillRect(0,y,leftWidth-1,trackHeight-1);
            g.setColour(c);g.fillRoundedRectangle(8.f,y+9.f,4.f,trackHeight-18.f,2.f);
            g.setColour(dim);g.setFont(10);g.drawText(String(i+1).paddedLeft('0',2),13,y,17,trackHeight,Justification::centred);
            g.setColour(i==selectedView?Colour(0xff3a4555).withAlpha(.35f):Colour(0xff202226).withAlpha(i%2?.35f:0.f));
            g.fillRect(a.getX(),y,a.getWidth(),trackHeight);
            g.setColour(line);g.drawHorizontalLine(y,static_cast<float>(a.getX()),static_cast<float>(a.getRight()));
            if(v.empty)continue;
            Graphics::ScopedSaveState scoped(g);g.reduceClipRegion(a.getX(),y,a.getWidth(),trackHeight);
            float x=timeX(v.start),w=std::max(5.f,timeX(v.start+v.duration)-x);
            Rectangle<float> clip(x+2,y+4.f,w-3,trackHeight-8.f);
            g.setColour(c.withAlpha(.23f));g.fillRoundedRectangle(clip,4.f);
            g.setColour(c.withAlpha(.76f));g.fillRoundedRectangle(clip.removeFromTop(17.f),3.f);
            g.setColour(Colour(0xff181a20));g.setFont(Font(11,Font::bold));g.drawText(v.name,roundToInt(x)+7,y+4,std::max(0,roundToInt(w)-12),17,Justification::centredLeft,true);
            g.setColour(c.brighter(.23f));g.setFont(11);
            if(v.kind==zion::Kind::audio&&!v.peaks.empty()) {
                float mid=y+trackHeight*.68f,amp=std::max(2.f,trackHeight*.27f-3);
                for(size_t j=0;j<v.peaks.size();++j){float px=x+static_cast<float>(j)*w/v.peaks.size(),h=std::min(1.f,v.peaks[j])*amp;g.drawVerticalLine(roundToInt(px),mid-h,mid+h);}
            } else if(v.duration>0) {
                for(auto& n:v.notes){float px=x+w*static_cast<float>(n.start/v.duration),nw=std::max(2.f,w*static_cast<float>(n.length/v.duration));
                    float py=y+23+(1.f-std::clamp((n.pitch-36)/60.f,0.f,1.f))*(trackHeight-30);g.fillRoundedRectangle(px,py,nw,2.5f,1.f);}
            }
        }
        if(recordingView) {
            int y=headerHeight+rulerHeight+selectedView*trackHeight;g.setColour(rose.withAlpha(.6f));
            g.fillRect(timeX(recordStartView),static_cast<float>(y+4),std::max(2.f,timeX(positionView)-timeX(recordStartView)),trackHeight-8.f);
        }
        {Graphics::ScopedSaveState scoped(g);g.reduceClipRegion(a);float x=timeX(positionView);g.setColour(Colour(0xffe5e8ed));g.drawVerticalLine(roundToInt(x),static_cast<float>(a.getY()),static_cast<float>(a.getBottom()));
           Path head;head.startNewSubPath(x-5,a.getY());head.lineTo(x+5,a.getY());head.lineTo(x,a.getY()+7);head.closeSubPath();g.fillPath(head);}
        // Master output in toolbar
        int mx=getWidth()-116;for(int i=0;i<2;++i) {float v=i==0?meterL:meterR;
            g.setColour(Colour(0xff16171a));g.fillRoundedRectangle(mx,62.f+i*12,99.f,7.f,2.f);
            g.setColour(v>=1?rose:Colour(0xff75cea4));g.fillRoundedRectangle(mx,62.f+i*12,std::clamp(v,0.f,1.f)*99,7.f,2.f);}
        // Separate console and actual signal meters.
        g.setColour(Colour(0xff25272d));g.fillRect(0,mixerY,getWidth(),getHeight()-mixerY);
        g.setColour(line);g.drawHorizontalLine(mixerY,0.f,static_cast<float>(getWidth()));g.drawHorizontalLine(mixerY+38,0.f,static_cast<float>(getWidth()));
        g.setColour(dim);g.setFont(11);g.drawText(showMixer?"CHANNEL STRIPS  /  GAIN & PAN":"LIVE MIDI KEYBOARD",234,mixerY+5,350,29,Justification::centredLeft);
        int consoleY=mixerY+43,consoleH=std::max(100,getHeight()-consoleY-34),cw=(getWidth()-24)/(zion::trackCount+1);
        if(showMixer) {
            for(int i=0;i<=zion::trackCount;++i) {
                int x=12+i*cw;bool isMaster=i==zion::trackCount;
                auto c=isMaster?Colour(0xffd3d7df):colours[i];
                g.setColour(i==selectedView?Colour(0xff343943):Colour(0xff2a2d33));g.fillRoundedRectangle(x+2.f,consoleY+1.f,cw-4.f,consoleH-2.f,5);
                g.setColour(c);g.fillRoundedRectangle(x+7.f,consoleY+3.f,cw-14.f,3.f,1.5f);
                g.setColour(ink);g.setFont(Font(12,Font::bold));g.drawText(isMaster?String("Stereo out"):view[i].name,x+8,consoleY+7,cw-16,17,Justification::centred,true);
                if(!isMaster) {g.setColour(dim);g.setFont(10);g.drawText("PAN",x+3,consoleY+49,cw-6,12,Justification::centred);}
                int mt=consoleY+65,mh=std::max(25,consoleH-96),meterX=x+cw-27;
                float v=isMaster?std::max(meterL,meterR):channelMeter[i];
                g.setColour(Colour(0xff121418));g.fillRoundedRectangle(meterX,mt,9.f,mh,3.f);
                float normalized=v<=0?0:std::clamp((20.f*std::log10(v)+60.f)/60.f,0.f,1.f);
                float filled=mh*normalized;g.setGradientFill(ColourGradient(Colour(0xffd8c66c),meterX,mt,Colour(0xff55ba8d),meterX,mt+mh,false));
                g.fillRoundedRectangle(meterX,mt+mh-filled,9.f,filled,2.f);
                if(v>=1){g.setColour(rose);g.fillRect(meterX,mt,9,3);}
                if(isMaster){
                    g.setColour(dim);g.setFont(11);g.drawText("MASTER",x,consoleY+30,cw,25,Justification::centred);
                    g.setColour(ink);g.setFont(Font(17,Font::bold));g.drawText(v>0?String(20.f*std::log10(v),1)+" dB":"−∞ dB",x+4,mt,cw-32,mh,Justification::centred);
                }
                g.setColour(dim);g.setFont(10);g.drawText(isMaster?"OUTPUT":(view[i].kind==zion::Kind::audio?"AUDIO":"INSTRUMENT"),x+5,consoleY+consoleH-15,cw-10,13,Justification::centred);
            }
        } else {g.setColour(dim);g.setFont(12);g.drawText("Select a MIDI track, then play the keys or your connected controller.",15,consoleY,getWidth()-30,29,Justification::centredLeft);}
        g.setColour(Colour(0xff1a1b20));g.fillRect(0,getHeight()-29,getWidth(),29);
    }

};

class App final : public JUCEApplication {
    class Window final : public DocumentWindow {
    public:
        Window():DocumentWindow("Zion Studio",bg,DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);setContentOwned(new Studio,true);setResizable(true,false);
            setResizeLimits(1120,830,2200,1600);centreWithSize(1380,900);setVisible(true);
        }
        void closeButtonPressed() override {JUCEApplication::getInstance()->systemRequestedQuit();}
    };
    std::unique_ptr<Window> window;
public:
    const String getApplicationName() override{return "Zion Studio";}
    const String getApplicationVersion() override{return "0.2.0";}
    void initialise(const String&) override{window=std::make_unique<Window>();}
    void shutdown() override{window.reset();}
    void systemRequestedQuit() override{
        AlertWindow::showOkCancelBox(AlertWindow::WarningIcon,"Quit Zion Studio?","Unsaved session changes will be lost. Save your project or export first.","Quit","Cancel",nullptr,
            ModalCallbackFunction::create([this](int result){if(result)quit();}));
    }
};
}
START_JUCE_APPLICATION(App)
