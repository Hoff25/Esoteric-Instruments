// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace studio {
struct Tutorial {const char* title; int page; const char* head[3]; const char* body[3];};
inline constexpr Tutorial guide[]={
#if EI_ANIMAL
    {"First exchange",0,{"Start with a little space","Hear the others move","Keep the pulse"},
     {"Press Space. Animalist takes turns automatically. Watch CALL and REPLY above the four rows. Each number identifies the foreground voice.","Press 1 to mute the whistle. Let the lower sound speak, then press 1 again. The clock kept running while it was muted.","Change to B for a different group of voices. The change waits for the next bar. Escape stops all sound, including the delay."}},
    {"Layer the voices",0,{"Follow a single line","Make a crossing","Move through the mix"},
     {"Drag Layers down to 1. Different voices can still take turns, but each new entrance replaces the previous one.","Raise Layers to 3. Lengthen the low call on stream 3 and shorten stream 1. Listen for little whistles crossing the long note.","Use Pan to separate two streams. Shift-click M to fade a stream over a bar. L mutes the group while keeping your individual choices."}},
    {"Speed and accents",0,{"Choose a pace","Move an accent","Let the rows drift"},
     {"Drag Speed from 1.00 x to 0.50 x during playback. Calls arrive half as often at the same pitch. For the base BPM, stop first.","Tap pads to add or remove accents. They guide the generator. Clear a row to let it rest. The number beside M sets its loop length.","Try 13 and 15 steps on two active rows. Raise Sync to pull calls closer to the grid. Press Land to realign the rows at the next bar."}},
    {"Shape the dialogue",0,{"Find a gap","Give the answer a memory","Repeat the experiment"},
     {"Reduce Activity to let a call hang before its reply. At zero the generators rest. Long echoes may still ring.","Raise Memory to keep more of a pitch contour between turns. Try less Memory and listen for changes of direction.","Note the Seed and change it. The next bar picks up the new sequence. Return to the old value and Reset to replay from its beginning."}},
    {"From howl to chatter",1,{"Choose one voice","Stretch it","Break it into bursts"},
     {"Use the numbered selectors in Voice Lab. A, S, F and G audition the four sounds. The other rows keep playing.","Choose Howl. Set a long Length and a slow Scan near 64. Lower Tune, then push Glide above 64 to hear a rising cry.","Switch to Chatter. Shorten Grain and increase Scatter. Keep the stream quiet enough that a sustained call can cross it."}},
    {"Machine and speech",1,{"Dial a machine","Bring your own voice","Hide the words"},
     {"Choose Dial-up. Raise Machine and Flutter to turn continuous pitch into a brittle, moving carrier.","Use Load WAV on the selected stream. Choose a mono or stereo WAV of eight seconds or less. Listen with its letter key.","Choose Shred after importing. It keeps your take. Increase Reverse, shorten Grain and vary Position. Saved sessions contain the original audio."}},
    {"Hold an echo",2,{"Find the gap","Capture one interval","Let it go"},
     {"Set Echo to 45% and Delay Time near 375 ms. Raise Feedback slowly. Echo changes the return level. Feedback sets the number of repeats.","Press Infinite while the phrase is audible. Loop Held means the last interval repeats without fresh input. New calls still play over it.","Release returns to decaying repeats. Clear Delay empties only the shared memory. Stop silences the entire device. Saving keeps settings, not the captured audio."}},
    {"EQ and envelopes",2,{"Bring a voice forward","Round off the beginning","Control the exit"},
     {"Use Air for high detail or Radio to narrow the sound. Compare with Flat. The EQ affects the whole ensemble before the delay.","Increase Attack to soften each entrance. Decay sets the fall from the peak. Sustain controls the level through the body of the call.","Raise Release for a soft ending. Changes apply on new calls. If the envelope is longer than the call, it scales to fit."}},
    {"Bitcrush the field",2,{"Start clean","Add edges","Leave some room"},
     {"Set Mix to 0%. Choose 8 bit and a Sample Hold of 4. With Mix at zero the crusher is bypassed.","Raise Mix to 30%. Reduce Depth for coarse steps and increase Sample Hold for metallic overtones. Listen to the high whistles.","Keep a little dry signal. Try Radio before the crusher and low Echo after it. Pull Mix back to compare at the same volume."}},
    {"Save and export",0,{"Keep both patterns","Make a listening copy","Separate the streams"},
     {"Stop and press Ctrl+Shift+S. Choose a new .emxstudy name. A and B share the master settings, while each stores its own patches and accents.","Press Ctrl+E. Pick Stereo mix and four bars. Add two seconds of tail for a softer ending. Export restarts the seeded dialogue from beat one.","Choose Track stems for individual WAVs. Align their starts. Each passes through its own copy of the master effects, so the sum can sound different."}},
#else
    {"First groove",0,{"Find the pulse","Pick a part","Change scenes"},
     {"Press Space. The kick holds the pulse. Listen to how the closed hat and snare change from the second bar. Generation is already active.","Choose a row name on the left. Its pads appear below. Levels adjusts the synth and output. Timing changes the selected row clock.","Choose B to hear the other pattern on the next bar. Press D to open Rain Kick. Press D again to return without stopping."}},
    {"Build a beat",0,{"Start empty","Set a backbeat","Shape the accent"},
     {"Use Session, New session, Empty project. Choose Kick, then turn on steps 1, 5, 9 and 13. Press Space.","Select Snare and add steps 5 and 13. Select Closed Hat and add steps 3, 7, 11 and 15.","Select Drum Accent and light step 1. Enable Accent on the kick and change Strength. The accent row itself makes no sound."}},
    {"Rain Kick",1,{"Listen to one hit","Shape the tail","Match the groove"},
     {"Turn Rain On. Press Hit. A WAV overrides the model until you choose Use Model. Turn monitors down before raising Drive.","Raise Rumble. Down falls in pitch, Flat holds and Up rises. Use Bend for finer changes. Tune shifts the whole kick.","Set Decay to 115 for a small gap before the next beat. Try 127 to fill the gap. A and B store independent kick shapes."}},
    {"Generated percussion",1,{"Keep the foundation","Vary one layer","Protect a step"},
     {"Enable a few closed hats and a snare in Groove. The generator leaves the kick alone. It never writes its accents into the pads.","Open Rain Kick and raise Variation. From bar two listen for extra attacks and missing hats. Set Seed to hear a different repeatable sequence.","Return to Groove and use Pin Pads in Fill. Protect a hit or rest to keep that step stable. Reset starts the seeded phrase again."}},
    {"Independent clocks",0,{"Start with After 16","Catch a meeting","Return together"},
     {"Load After 16 under Session presets. Select Closed Hat and open Timing. A 15-step row drifts against 16 kick steps.","Set Meet Step to 3 and Max Bars to 8. During playback press Meet Kick. Their next shared hit gets a single echo.","Try a triplet or a length of 19. P2 reaches steps 17 to 32. Land brings every row back to step 1 on the next bar."}},
    {"Sculpt the bass",0,{"Add a note","Shape the filter","Record movement"},
     {"Select S1 Bass. Trigger places notes. Edit selects one so you can change Note and Gate. Extend Gate into the next note for a slide.","Open Levels and drag Cutoff during playback. Increase Resonance slowly. Use Drive to thicken the tone.","On S1 press Rec and move Cutoff through one cycle. Stop after the take finishes. Choose the smooth or stepped motion to hear it back."}},
    {"Use your own kit",0,{"Bring a sample","Edit the hit","Pack it"},
     {"Select a drum. Drop a WAV on its row or choose Import in Sound. Use mono or stereo WAVs up to eight seconds and 16 MiB.","Listen previews the sample. Assign puts it on the row. Now adjust Pitch, Start, End, Fade and Gain.","Save embeds the samples in use. Export a Sample set to get the drum WAVs for both A and B. Imported source material is also included."}},
    {"Sends and throws",0,{"Process one part","Send it into space","Catch one hit"},
     {"On FX select Filter or Saturate and adjust Amount. The insert affects just the selected part.","Raise Delay Send on the snare and Room Send on S2. Each track has its own sends. The return settings are shared.","Hold Throw through a hit for a single echo. Release early to cancel. A track mute lets the return ring. Stop clears all tails."}},
    {"Write an ending",0,{"Choose the source","Hear a variation","Keep a take"},
     {"On S1 open Fill. Read steps 1 to 8 and write steps 9 to 16. Pin Pads protects notes and rests. Empty Only preserves existing hits.","Repeat copies the source. Try Random, Continue or Answer. Use Replace to rewrite unpinned notes. New Take previews one cycle.","Keep writes the outlined steps. Undo reverses the last kept fill. Cancel drops the idea. Save before opening another project."}},
    {"Synth replies",0,{"Make a call","Give S2 a turn","Keep your favourite"},
     {"Set S1 and S2 to 16 steps of 1/16. Put a short phrase on S1 and leave space on S2. Unmute S2 and press Play.","Open Replies and press Arm S2. After one full S1 bar, S2 has four bars to reply. Each can add up to three attacks.","Freeze holds a reply for the remaining bars. Keep writes it to S2. Stop before exporting a mix or six stems with Ctrl+E."}},
#endif
};
static_assert(sizeof(guide)/sizeof(guide[0])==10);
}
