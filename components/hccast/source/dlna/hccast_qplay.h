#ifndef __HCCAST_QPLAY_H__
#define __HCCAST_QPLAY_H__


// Define the track metadata structure
typedef struct
{
	char *metadata;
    char **trackURIs;     // Array of URIs from trackURIs (NULL-terminated)
    int   trackURI_count;// Number of URIs in trackURIs
    int   trackURI_idx;  // Current URI index being tried
    char *trackURI;      // Current working URI (shortcut to trackURIs[trackURI_idx])
    char *title;           // Track title
    char *creator;         // Track creator/artist
    char *album;           // Album name
    char *albumArtURI;     // Album art URL
    char *songID;          // Song ID
    char *duration;        // Track duration
    char *protocolInfo;    // Protocol information
    int hq;                // HQ flag
    int sq;                // SQ flag
} qplay_metadata_t;

#ifdef __cplusplus
extern "C" {
#endif

int hccast_qplay_set_queue_id(const char *queue_id);
int hccast_qplay_play(void);
int hccast_qplay_play_next(void);
int hccast_qplay_play_nr(const char *track_nr);
void hccast_qplay_print_tracks(void);
int hccast_qplay_meta_callback(void);
int hccast_qplay_get_uri(char **uri);
int hccast_qplay_get_metadata(char **s);
int hccast_qplay_get_metadatas(char **s);
int hccast_qplay_clear_queue(void);
int hccast_qplay_set_auth_param(const char *mid, const char *did, const unsigned char *psk, int psk_len);

#ifdef __cplusplus
}
#endif

#endif
