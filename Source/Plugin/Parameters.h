// Singer Loop — identificadores de parámetros.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace sl::ids {

inline constexpr const char* bars      = "bars";        // LOOP LENGTH
inline constexpr const char* recSlot   = "recslot";     // REC SLOT
inline constexpr const char* autoFade  = "autofade";    // AUTO FADE
inline constexpr const char* stretch   = "stretch";     // TIME STRETCH
inline constexpr const char* stopMode  = "stopmode";    // AL PARAR: SILENCIO / MAIN
inline constexpr const char* tone      = "tone";        // TONO de prueba
inline constexpr const char* volume    = "volume";      // Volumen (dB)
inline constexpr const char* input     = "input";       // Volumen de entrada (dB), desde la 1.2
inline constexpr const char* section   = "section";     // LOOP LENGTH hasta el localizador siguiente, desde la 1.4 (con MASTER LINK)
inline constexpr const char* scene     = "scene";       // el loop sigue a la escena, desde la 1.4 (con MASTER LINK)
inline constexpr const char* trigMode  = "trigmode";    // cómo se interpretan los botones mapeados desde el host

// Botones: sirven para mapear un pad / tecla / CC de MIDI desde el DAW (en Live: Cmd/Ctrl+M).
inline constexpr const char* trigCapture  = "t_capture";
inline constexpr const char* trigPlayStop = "t_playstop";
inline constexpr const char* trigSlotA    = "t_slota";
inline constexpr const char* trigSlotB    = "t_slotb";
inline constexpr const char* trigSlotC    = "t_slotc";
inline constexpr const char* trigNextBar  = "t_nextbar";

inline constexpr const char* triggers[6] = { trigCapture, trigPlayStop, trigSlotA, trigSlotB, trigSlotC, trigNextBar };
inline constexpr const char* triggerNames[6] = { "CAPTURE", "PLAY / STOP", "SLOT A", "SLOT B", "SLOT C", "NEXT BAR" };

} // namespace sl::ids
