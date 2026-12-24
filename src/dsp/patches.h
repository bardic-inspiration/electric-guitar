// Patches: named snapshots of every effect in the rig.
//
// A patch file is JSON:
//   { "version": 1, "patches": [ { "name": "...", "bank": "...", "note": "...", "level": 0,
//       "fx": { "<module>": <setting>, ... },      scene A; modules not listed are switched off
//       "b":  { "<module>": <setting>, ... } } ] } scene B, as changes to scene A (optional)
// where <setting> is one of
//   "Preset name"                       the module's preset
//   ["Preset name", { "key": value }]   a preset with some values changed
//   { "key": value, ... }               the module's defaults with these values ("on": false keeps it off)
//   true / false                        on with what it has / off
// Choice values may be given by name ("mode": "FUZZ") or index. `level` (dB) trims the patch's
// output so patches sit at the same loudness.
//
// A patch covers the effects and the patch trim only: input gain, master volume, tempo and the
// looper are the player's, not the patch's.
#pragma once
#include <string>
#include <vector>
#include "engine.h"
#include "json.h"

namespace gx {

struct Patch {
  std::string name, bank, note;
  bool user = false;
  bool hasB = false;
  std::vector<float> a, b;     // one value per entry of PatchBank::controlled()
  std::string warnings;        // anything in the file that could not be resolved
};

class PatchBank {
 public:
  explicit PatchBank(const Engine& layout);

  // Engine parameter indices a patch sets, in a fixed order.
  const std::vector<int>& controlled() const { return ctl_; }

  bool loadFactory(std::string* error = nullptr);
  bool addJson(std::string_view text, bool user, std::string* error = nullptr);
  void clearUser();

  int size() const { return int(patches_.size()); }
  const Patch& at(int i) const { return patches_[size_t(i)]; }
  int find(std::string_view name) const;
  std::vector<std::string> banks() const;      // in order of first appearance

  const std::vector<float>& values(int i, bool sceneB) const { const Patch& p = at(i); return sceneB && p.hasB ? p.b : p.a; }
  void apply(Engine& e, int i, bool sceneB = false) const;
  std::vector<float> capture(const Engine& e) const;
  void restore(Engine& e, const std::vector<float>& v) const;

  // One patch as JSON, in the raw-values form. b may be empty.
  json::Value toJson(const std::string& name, const std::string& bank, const std::string& note,
                     const std::vector<float>& a, const std::vector<float>& b) const;
  // Replaces a user patch of the same name, or appends. Returns its index.
  int putUser(const std::string& name, const std::string& note, const std::vector<float>& a, const std::vector<float>& b);
  bool removeUser(int i);
  std::string userJson() const;                // every user patch, as a file

 private:
  struct Mod { int slot; const ModuleInfo* info; int first; int on; };   // first/on index into ctl_
  bool resolve(const json::Value& fx, std::vector<float>& v, bool isB, std::string& warn) const;
  bool setting(const Mod& m, const json::Value& s, std::vector<float>& v, std::string& warn) const;
  std::vector<Mod> mods_;
  std::vector<int> ctl_;
  std::vector<float> off_;       // everything off, at defaults
  int trim_ = -1;
  std::vector<Patch> patches_;
};

const std::string& factoryPatchesJson();   // patches/factory.json, embedded at build time

}  // namespace gx
