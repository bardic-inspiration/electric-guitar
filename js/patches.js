/* GX-01 · patches: whole-rig snapshots built from module presets.
   fx: { moduleId: 'Preset name' | ['Preset name', { param: value, … }] }. Modules not listed are switched off. */
GX.patches = [
  { name: 'Clean',        fx: { comp: 'Gentle', cab: 'Combo 1x12', reverb: 'Studio' } },
  { name: 'Sparkle',      fx: { comp: 'Squash', eq: 'Bright', cab: 'Bright Clean', mod: 'Chorus', reverb: 'Plate' } },
  { name: 'Blues',        fx: { noise: 'Light', drive: 'Blues Drive', cab: 'Combo 1x12', reverb: 'Small Room' } },
  { name: 'Crunch',       fx: { noise: 'Medium', drive: 'Crunch', eq: 'Mid Push', cab: 'Open 2x12', reverb: 'Studio' } },
  { name: 'Classic Rock', fx: { noise: 'Medium', drive: 'Classic Rock', cab: 'Closed 4x12', delay: ['Slapback', { mix: .2 }], reverb: 'Studio' } },
  { name: 'High Gain',    fx: { noise: 'High Gain', drive: 'High Gain', eq: 'Scoop', cab: 'Closed 4x12', reverb: 'Small Room' } },
  { name: 'Lead',         fx: { noise: 'Medium', comp: ['Sustain', { level: 8 }], drive: 'Classic Rock', eq: 'Cut Through', cab: 'Closed 4x12', delay: 'Dotted Eighth', reverb: 'Hall' } },
  { name: 'Fuzz',         fx: { noise: 'Medium', drive: 'Fuzz', cab: 'Open 2x12', reverb: 'Studio' } },
  { name: 'Funk',         fx: { comp: 'Funk Snap', filter: 'Funk Quack', cab: 'Combo 1x12', reverb: 'Small Room' } },
  { name: 'Surf',         fx: { eq: ['Bright', { level: 2 }], cab: 'Vintage', mod: 'Tremolo', reverb: ['Spring', { mix: .38 }] } },
  { name: 'Ambient',      fx: { comp: 'Sustain', mod: 'Deep Chorus', cab: 'Open 2x12', delay: 'Ambient Wash', reverb: 'Cathedral' } },
  { name: 'Shoegaze',     fx: { noise: 'Light', drive: 'Fuzz', mod: 'Jet Flanger', cab: 'Open 2x12', delay: 'Ambient Wash', reverb: 'Ambient' } },
  { name: 'Dry',          fx: {} },
];
