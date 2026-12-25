#include "Takes.h"
#include <algorithm>
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Processor.h"
#include "log.h"

namespace gxapp {
using gx::LogLevel;
using gx::logf;

namespace {
constexpr float kFull = 0.999f;         // an interface's converters stop here
constexpr const char* kDry = " dry.wav";
double rounded(double v, double step) { return std::round(v / step) * step; }
std::unique_ptr<juce::AudioFormatReader> open(const juce::File& f) {      // null if it cannot be read
  auto in = f.createInputStream();
  if (!in) return nullptr;
  std::unique_ptr<juce::AudioFormatReader> r{ juce::WavAudioFormat().createReaderFor(in.release(), true) };
  return r && r->sampleRate > 0 ? std::move(r) : nullptr;
}
}  // namespace

Takes::Takes(Processor& p)
    : proc_(p), folder_(juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Electric Guitar")) {}

Takes::~Takes() { stopRecording(); }

// -------------------------------------------------------------------------------------- recording

double Takes::recordedSeconds() const { return recording_ ? proc_.engine.recorder().seconds() : 0.0; }

juce::String Takes::patchLabel() const {
  const int i = proc_.patch();
  const bool ab = i >= 0 && i < proc_.bank.size() && proc_.bank.at(i).hasB;
  return proc_.patchName() + (ab || proc_.sceneB() ? (proc_.sceneB() ? " (B)" : " (A)") : "") + (proc_.dirty() ? ", edited" : "");
}

bool Takes::record() {
  if (recording_) return true;
  stopPlaying();
  const auto refuse = [this](const juce::String& why) {
    say(why);
    logf(LogLevel::Warn, "takes", "%s", why.toRawUTF8());
    changed.sendChangeMessage();
    return false;
  };
  if (proc_.host && !proc_.host->power()) return refuse("Audio is off: press PWR first");
  if (const auto made = folder_.createDirectory(); made.failed()) return refuse("Cannot create " + folder_.getFullPathName());

  now_ = {};
  now_.when = juce::Time::getCurrentTime();
  now_.patch = patchLabel();
  const juce::String stem = juce::File::createLegalFileName(now_.when.formatted("%Y-%m-%d %H%M%S ") + proc_.patchName()).trim();
  now_.id = stem;
  for (int k = 2; folder_.getChildFile(now_.id + kDry).exists(); k++) now_.id = stem + " " + juce::String(k);
  now_.dry = folder_.getChildFile(now_.id + kDry);
  now_.wet = folder_.getChildFile(now_.id + " wet.wav");
  now_.meta = folder_.getChildFile(now_.id + ".json");

  start_ = describe();
  changes_ = juce::Array<juce::var>();
  lastPatch_ = now_.patch;
  std::string err;
  if (!proc_.engine.recorder().start(U(now_.dry.getFullPathName()), U(now_.wet.getFullPathName()), proc_.engine.sampleRate(), &err)) return refuse(S(err));
  recording_ = true;
  writeMeta(false);
  say({});
  logf(LogLevel::Info, "takes", "recording \"%s\"", now_.id.toRawUTF8());
  changed.sendChangeMessage();
  return true;
}

void Takes::stopRecording() {
  if (!recording_) return;
  recording_ = false;
  proc_.engine.recorder().stop();
  const auto res = proc_.engine.recorder().result();
  if (res.frames == 0) {                // the device never delivered anything
    for (const auto& f : { now_.dry, now_.wet, now_.meta }) f.deleteFile();
    say(res.error.empty() ? juce::String("Nothing was recorded: no audio arrived") : S(res.error));
  } else {
    now_.seconds = res.seconds();
    now_.peakDb = juce::Decibels::gainToDecibels(res.peak, -120.0f);
    now_.clipped = res.inputPeak >= kFull;
    now_.gaps = res.dropped > 0;
    writeMeta(true);
    if (!res.error.empty()) say(S(res.error));
    else if (now_.clipped) say("The interface's input clipped: turn its gain down and record again");
    else if (now_.gaps) say("The disk could not keep up and part of the take is missing");
    else if (now_.peakDb < -40.0f) say("Very quiet: check the input channel and the interface's gain");
    else if (res.seconds() >= gx::Recorder::kMaxSeconds - 0.1) say("Stopped at the 10 minute limit");
    else say({});
  }
  logf(message_.isEmpty() ? LogLevel::Info : LogLevel::Warn, "takes", "\"%s\": %.1f s, peak %.1f dB. %s", now_.id.toRawUTF8(), res.seconds(), double(now_.peakDb), message_.toRawUTF8());
  rescan();
}

void Takes::poll() {
  if (playing_.isNotEmpty() && loopRate_ != proc_.engine.sampleRate()) {
    const juce::String id = playing_;
    for (int i = 0; i < int(list_.size()); i++) if (list_[size_t(i)].id == id) { play(i); break; }
  }
  if (!recording_) return;
  if (const juce::String p = patchLabel(); p != lastPatch_) {
    lastPatch_ = p;
    auto* o = new juce::DynamicObject();
    o->setProperty("at", rounded(recordedSeconds(), 0.01));
    o->setProperty("patch", p);
    changes_.append(juce::var(o));
  }
  if (!proc_.engine.recorder().active()) stopRecording();     // time limit, disk error or a new sample rate
}

// Every setting as the app has it now, under the names gx uses ("amp.gain").
juce::var Takes::describe() const {
  auto* o = new juce::DynamicObject();
  for (int i = 0; i < proc_.engine.numParams(); i++) {
    const auto& ref = proc_.engine.param(i);
    if (ref.def && ref.def->isChoice()) o->setProperty(S(ref.id), S(ref.def->opts[size_t(juce::jlimit(0, int(ref.def->opts.size()) - 1, juce::roundToInt(proc_.value(i))))]));
    else o->setProperty(S(ref.id), rounded(double(proc_.value(i)), 1e-4));
  }
  return juce::var(o);
}

void Takes::writeMeta(bool finished) {
  auto* o = new juce::DynamicObject();
  const juce::var root(o);
  o->setProperty("patch", now_.patch);
  o->setProperty("note", now_.note);
  o->setProperty("recorded", now_.when.toISO8601(true));
  o->setProperty("app", GX_VERSION);
  if (finished) {
    o->setProperty("seconds", rounded(now_.seconds, 0.01));
    o->setProperty("peakDb", rounded(double(now_.peakDb), 0.1));
    o->setProperty("clipped", now_.clipped);
    o->setProperty("gaps", now_.gaps);
  }
  if (changes_.size() > 0) o->setProperty("changes", changes_);
  o->setProperty("settings", start_);
  if (!now_.meta.replaceWithText(juce::JSON::toString(root))) logf(LogLevel::Error, "takes", "cannot write %s", now_.meta.getFullPathName().toRawUTF8());
}

// --------------------------------------------------------------------------------------- the list

void Takes::rescan() {
  list_.clear();
  for (const auto& f : folder_.findChildFiles(juce::File::findFiles, false, juce::String("*") + kDry)) {
    if (recording_ && f == now_.dry) continue;
    Take t;
    t.id = f.getFileName().dropLastCharacters(juce::String(kDry).length());
    t.dry = f;
    t.wet = folder_.getChildFile(t.id + " wet.wav");
    t.meta = folder_.getChildFile(t.id + ".json");
    const juce::var m = juce::JSON::parse(t.meta);            // void if the file is missing
    t.patch = m.getProperty("patch", t.id).toString();
    t.note = m.getProperty("note", {}).toString();
    t.when = m.hasProperty("recorded") ? juce::Time::fromISO8601(m["recorded"].toString()) : f.getLastModificationTime();
    t.peakDb = float(double(m.getProperty("peakDb", -120.0)));
    t.clipped = m.getProperty("clipped", false);
    t.gaps = m.getProperty("gaps", false);
    if (const auto r = open(f)) t.seconds = double(r->lengthInSamples) / r->sampleRate;
    list_.push_back(t);
  }
  std::sort(list_.begin(), list_.end(), [](const Take& a, const Take& b) { return a.when != b.when ? a.when > b.when : a.id > b.id; });
  changed.sendChangeMessage();
}

void Takes::setNote(int index, const juce::String& note) {
  if (index < 0 || index >= int(list_.size())) return;
  Take& t = list_[size_t(index)];
  juce::var m = juce::JSON::parse(t.meta);
  if (!m.isObject()) m = juce::var(new juce::DynamicObject());
  m.getDynamicObject()->setProperty("note", note.trim());
  if (t.meta.replaceWithText(juce::JSON::toString(m))) { t.note = note.trim(); say({}); }
  else say("Cannot write " + t.meta.getFullPathName());
  changed.sendChangeMessage();
}

bool Takes::remove(int index) {
  if (index < 0 || index >= int(list_.size())) return false;
  const Take t = list_[size_t(index)];
  if (playing_ == t.id) stopPlaying();
  bool ok = true;
  for (const auto& f : { t.dry, t.wet, t.meta })
    if (f.existsAsFile()) ok = f.moveToTrash() && ok;
  say(ok ? juce::String() : "Could not delete all files of " + t.id);
  rescan();
  return ok;
}

// --------------------------------------------------------------------------------------- playback

bool Takes::play(int index) {
  if (recording_ || index < 0 || index >= int(list_.size())) return false;
  stopPlaying();
  const Take& t = list_[size_t(index)];
  const auto r = open(t.dry);
  const double sr = proc_.engine.sampleRate();
  if (!r || r->lengthInSamples < 64) { say("Cannot read " + t.dry.getFileName()); changed.sendChangeMessage(); return false; }
  const int n = int(juce::jmin(r->lengthInSamples, juce::int64(r->sampleRate * (gx::Recorder::kMaxSeconds + 1))));
  juce::AudioBuffer<float> file(1, n);
  r->read(&file, 0, n, 0, true, false);
  std::vector<float> x;
  if (std::abs(r->sampleRate - sr) < 0.5) {
    x.assign(file.getReadPointer(0), file.getReadPointer(0) + n);
  } else {                              // recorded at another rate than the device runs at now
    const double ratio = r->sampleRate / sr;
    x.resize(size_t(double(n) / ratio));
    juce::WindowedSincInterpolator().process(ratio, file.getReadPointer(0), x.data(), int(x.size()), n, 0);
  }
  const int fade = juce::jmin(int(0.005 * sr), int(x.size()) / 2);     // no click where the loop closes
  for (int i = 0; i < fade; i++) { const float g = float(i) / float(fade); x[size_t(i)] *= g; x[x.size() - 1 - size_t(i)] *= g; }
  {
    const juce::SpinLock::ScopedLockType hold(lock_);
    loop_.swap(x);
    pos_ = 0;
    length_ = int(loop_.size());
  }
  loopRate_ = sr;
  playing_ = t.id;
  say(proc_.host && !proc_.host->power() ? juce::String("Audio is off: press PWR to hear it") : juce::String());
  changed.sendChangeMessage();
  return true;
}

void Takes::stopPlaying() {
  if (playing_.isEmpty()) return;
  std::vector<float> old;                                     // freed here, not under the lock
  {
    const juce::SpinLock::ScopedLockType hold(lock_);
    length_ = 0;
    loop_.swap(old);
  }
  playing_.clear();
  changed.sendChangeMessage();
}

double Takes::position() const { const int n = length_.load(); return n > 0 ? double(pos_.load()) / n : 0.0; }

void Takes::fillInput(float* l, float* r, int n, float trimDb) {
  if (length_.load(std::memory_order_relaxed) == 0) return;
  const juce::SpinLock::ScopedTryLockType hold(lock_);
  const int len = int(loop_.size());
  if (!hold.isLocked()) {               // being swapped right now: a moment of silence
    juce::FloatVectorOperations::clear(l, n);
    juce::FloatVectorOperations::clear(r, n);
    return;
  }
  if (len == 0) return;
  const float g = juce::Decibels::decibelsToGain(-trimDb, -200.0f);
  int p = pos_.load(std::memory_order_relaxed);
  for (int i = 0; i < n; i++) {
    // on both channels, whichever is selected; the engine takes anything beyond 8 for a fault
    l[i] = r[i] = juce::jlimit(-7.9f, 7.9f, loop_[size_t(p)] * g);
    if (++p >= len) p = 0;
  }
  pos_.store(p, std::memory_order_relaxed);
}

}  // namespace gxapp
