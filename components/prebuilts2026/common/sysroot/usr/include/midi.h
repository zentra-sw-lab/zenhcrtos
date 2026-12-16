/*
 * midi.h -- Midi Processing library 
 *
 * This file is part of midilib.
*/

#ifndef MIDI_LIB_H
#define MIDI_LIB_H

/* library version number */
#define LIBMIDI_VER_MAJOR 0L
#define LIBMIDI_VER_MINOR 4L
#define LIBMIDI_VER_MICRO 6L
#define LIBMIDI_VERSION     \
      ((LIBMIDI_VER_MAJOR << 16) | \
       (LIBMIDI_VER_MINOR <<  8) | \
       (LIBMIDI_VER_MICRO      ))

/* public constants */
#define Midi_MO_LOG_VOLUME        0x0001
#define Midi_MO_ENHANCED_RESAMPLING 0x0002
#define Midi_MO_REVERB            0x0004
#define Midi_MO_LOOP              0x0008
#define Midi_MO_SAVEASTYPE0       0x1000
#define Midi_MO_ROUNDTEMPO        0x2000
#define Midi_MO_STRIPSILENCE      0x4000
#define Midi_MO_TEXTASLYRIC       0x8000

/* conversion options */
#define Midi_CO_XMI_TYPE          0x0010
#define Midi_CO_FREQUENCY         0x0020

/* for Midi_GetString */
#define Midi_GS_VERSION           0x0001

/* set our symbol export visibility */
#if defined _WIN32 || defined __CYGWIN__
  /* ========== NOTE TO WINDOWS DEVELOPERS:
   * If you are compiling for Windows and will link to the static library
   * (libMidi.a with MinGW, or midi_static.lib with MSVC, etc),
   * you must define MIDI_STATIC in your project. Otherwise dllimport
   * will be assumed. */
# if defined(MIDI_BUILD) && defined(DLL_EXPORT)             /* building libMidi as a dll for windows */
#  define Midi_SYMBOL __declspec(dllexport)
# elif defined(MIDI_BUILD) || defined(MIDI_STATIC)      /* building or using static libMidi for windows */
#  define Midi_SYMBOL
# else                                                                  /* using libMidi dll for windows */
#  define Midi_SYMBOL __declspec(dllimport)
# endif
#elif defined(MIDI_BUILD)
# if defined(SYM_VISIBILITY)    /* __GNUC__ >= 4, or older gcc with backported feature */
#  define Midi_SYMBOL __attribute__ ((visibility ("default")))
/*
# elif defined(__SUNPRO_C) && (__SUNPRO_C >= 0x590)
#  define Midi_SYMBOL __attribute__ ((visibility ("default")))
*/
# elif defined(SYM_LDSCOPE)     /* __SUNPRO_C >= 0x550 */
#  define Midi_SYMBOL __global
# elif defined(__OS2__) && defined(__WATCOMC__) && defined(__SW_BD)
#  define Midi_SYMBOL __declspec(dllexport)
# else
#  define Midi_SYMBOL
# endif
#else
#  define Midi_SYMBOL
#endif

#include <stdint.h>

#if defined(__cplusplus)
extern "C" {
#endif

struct Midi_Info {
    char *copyright;
    uint32_t current_sample;
    uint32_t approx_total_samples;
    uint16_t mixer_options;
    uint32_t total_midi_time;
};

typedef void midi;

typedef void * (*Midi_VIO_Allocate)(const char *, uint32_t *);
typedef void   (*Midi_VIO_Free)(void *);

struct Midi_VIO {
    /*
    This function should allocate a buffer which has the size
    of the requested file plus one (size+1), fill the buffer
    with the file content, and the second parameter with the
    size of the file.

    The buffer is in possession of midi until the free_file
    function is called with the buffer address as argument.
    */
    Midi_VIO_Allocate allocate_file;

    /*
    This function should free the memory of the given buffer.
    */
    Midi_VIO_Free free_file;
};

Midi_SYMBOL const char * Midi_GetString (uint16_t info);
Midi_SYMBOL long Midi_GetVersion (void);
Midi_SYMBOL int Midi_Init (const char *config_file, uint16_t rate, uint16_t mixer_options);
Midi_SYMBOL int Midi_InitVIO(struct Midi_VIO * callbacks, const char *config_file, uint16_t rate, uint16_t mixer_options);
Midi_SYMBOL int Midi_MasterVolume (uint8_t master_volume);
Midi_SYMBOL midi * Midi_Open (const char *midifile);
Midi_SYMBOL midi * Midi_OpenBuffer (const uint8_t *midibuffer, uint32_t size);
Midi_SYMBOL int Midi_GetMidiOutput (midi *handle, int8_t **buffer, uint32_t *size);
Midi_SYMBOL int Midi_GetOutput (midi *handle, int8_t *buffer, uint32_t size);
Midi_SYMBOL int Midi_SetOption (midi *handle, uint16_t options, uint16_t setting);
Midi_SYMBOL int Midi_SetCvtOption (uint16_t tag, uint16_t setting);
Midi_SYMBOL int Midi_ConvertToMidi (const char *file, uint8_t **out, uint32_t *size);
Midi_SYMBOL int Midi_ConvertBufferToMidi (const uint8_t *in, uint32_t insize,
                                            uint8_t **out, uint32_t *size);
Midi_SYMBOL struct Midi_Info * Midi_GetInfo (midi * handle);
Midi_SYMBOL int Midi_FastSeek (midi * handle, unsigned long int *sample_pos);
Midi_SYMBOL int Midi_SongSeek (midi * handle, int8_t nextsong);
Midi_SYMBOL int Midi_Close (midi * handle);
Midi_SYMBOL int Midi_Shutdown (void);
Midi_SYMBOL char * Midi_GetLyric (midi * handle);

Midi_SYMBOL char * Midi_GetError (void);
Midi_SYMBOL void Midi_ClearError (void);


/* NOTE: Not Yet Implemented Or Tested Properly */
/* Due to delay in audio output in the player, this is not being developed
   further at the moment. Further Development will occur when output latency
   has been reduced enough to "appear" instant.
Midi_SYMBOL int Midi_Live (midi * handle, uint32_t midi_event);
 */

/* reserved for future coding
 * need to change these to use a time for cmd_pos and new_cmd_pos

Midi_SYMBOL int Midi_InsertMidiEvent (midi * handle, uint8_t char midi_cmd, *char midi_cmd_data, unsigned long int midi_cmd_data_size, unsigned long int *cmd_pos);
Midi_SYMBOL int Midi_DeleteMidiEvent (midi * handle, uint8_t char midi_cmd, unsigned long int *cmd_pos);
Midi_SYMBOL int Midi_MoveMidiEvent (midi * handle, , uint8_t char midi_cmd, unsigned long int *cmd_pos, unsigned long int *new_cmd_pos);
 */

#if defined(__cplusplus)
}
#endif

#endif /* MIDI_LIB_H */
