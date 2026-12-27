// The venue importer's World Tour-era steps (GH Metallica's and GH Van Halen's zones; venue_import.cpp): the ones that
// work on one file's bytes. Our own reading of the formats (our Python prototype: wt_scene.py, wt_skin.py, ska19a.py
// and ghm_fixes.py), which these follow step by step: the launcher's packs are the prototype's byte for byte. Errors
// are thrown as std::runtime_error.

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace launcher::venue_wt {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

// --- scenes and skins (wt_scene.py, wt_skin.py; venue_wt_models.cpp) -------------------------------------------------

// A World Tour-era static scene (.scn): [0, FAAABACA x7] and its material block at 0x20 (wt_scene.is_wt).
bool IsWtScene(Span g);
// A World Tour-era skin: its material block at 0x20 (wt_scene.is_wt_skin).
bool IsWtSkin(Span g);
// A World Tour-era static scene in WoR's layout (wt_scene.convert): the materials (the character templates' parameter
// lists where their count differs, then GH5 -> WoR's rules, the jumbotron screens' gain, hidden
// paint made black), the records re-laid. `records` its record count.
Bytes WtSceneToWor(Span scn, int* records = nullptr);
// World Tour's own scenes and skins (wt70.to_wt90): mesh records of 0x70 bytes re-laid
// in GH Van Halen's 0x90 layout, the new array appended at the scene's end (+0x80 pointed at it); anything else as it
// is. `quads`: the primitive-13 records (-1 when nothing changed).
Bytes ToWt90(Span g, int* quads = nullptr);
// A World Tour-era skin of a zone (GH Metallica's encore props, The Forum's guest) in WoR's layout (wt_skin.convert):
// through the character converter when every material is a character template, else stream A kept whole
// (wt_skin.prop_to_gh5), then GH5 -> WoR. `character` says which.
Bytes WtZoneSkinToWor(Span skin, bool* character = nullptr);

// --- animations (ska19a.py, ghm_fixes.py; venue_wt_anims.cpp) ---------------------------------------------------------

// A .ska's length in frames at 30 a second (ghm_fixes.ska_frames: its duration, a float at 0x28, rounded).
int SkaFrames(Span ska);
// The mic chain's bones (BONE_MIC_STAND .. BONE_MIC_MICROPHONE, 122-125): their bind rotations as GH Metallica's
// GSB_S_Metallica_NoTempo_01_short carries them, s16 x, y, z (ghm_fixes._mic_bind_rotations).
using MicRotations = std::map<int, std::array<int16_t, 3>>;
MicRotations MicBindRotations(Span gsb_s_metallica_notempo_01_short);
// Per mic chain bone, GH Metallica's band skeleton's bind translation minus WoR's (ghm_fixes.mic_shift: James's
// skeleton against WoR's GH_Rocker_Axel_1; bones whose shift is under 1e-5 left out).
using MicShift = std::map<int, std::array<double, 3>>;
MicShift MicShiftFrom(Span ghm_james_ske, Span wor_axel_1_ske);
// A .ska (version 0x19A) with constant bind tracks for the mic chain (ghm_fixes.mic_tracks), or nullopt when it has
// them or no hand IK targets.
std::optional<Bytes> MicTracks(Span ska, const MicRotations& rotations);
// A .ska (0x19A) with `shift` added to every translation key of the mic chain's bones, the layout unchanged
// (ghm_fixes.shift_mic_chain). `done` bones shifted, `missing` bones without a translation track.
Bytes ShiftMicChain(Span ska, const MicShift& shift, int* done = nullptr, int* missing = nullptr);
// A band member's encore anim for WoR's skeletons (ghm_fixes.encore_mic_shift): MicTracks first when it has none, then
// ShiftMicChain. nullopt for an anim that is not 0x19A with 128 bones; `tracks` set when MicTracks added them.
std::optional<Bytes> EncoreMicShift(Span ska, const MicRotations& rotations, const MicShift& shift,
                                    bool* tracks = nullptr);
// A .ska (0x19A, 0x1F4) with other tracks for some bones that have one: rotation keys (u16 time in 60ths, s16 x, y, z)
// and translation keys (float time, x, y, z), at most 0xFFFF bytes each.
Bytes WithTracks(Span ska, const std::map<int, Bytes>& rot, const std::map<int, Bytes>& trans);
// The rotation (x, y, z, w) of each of the left hand's finger bones in a hand's anim: a pose (static, four floats a
// bone) or a short anim that holds one (its first keys).
using FingerPose = std::map<int, std::array<double, 4>>;
FingerPose LeftFingerPose(Span pose);
// From `tick` on (60ths of a second of the anim) the hand goes to `pose`.
struct FingerChange {
  int tick = 0;
  const FingerPose* pose = nullptr;
};
// A .ska (0x19A) with poses added to the left hand's fingers: `first`, then each change in order, blended as GH
// Metallica does. nullopt when it is another version, a finger has no track or a track would be too long.
std::optional<Bytes> AddFingerPoses(Span ska, const FingerPose& first, const std::vector<FingerChange>& changes);

}  // namespace launcher::venue_wt
