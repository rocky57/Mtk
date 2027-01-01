#!/usr/bin/env python3
"""Host regression tests for current/payload/nanonet/yt-client.h."""
import os
import pathlib
import shlex
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent

TEST_C = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "yt-client.h"

int main(void) {
 char id[16];
 assert(yt_extract_video_id("dQw4w9WgXcQ", id, sizeof id) && !strcmp(id, "dQw4w9WgXcQ"));
 assert(yt_extract_video_id("https://www.youtube.com/watch?v=jfKfPfyJRdk&t=10", id, sizeof id) && !strcmp(id, "jfKfPfyJRdk"));
 assert(yt_extract_video_id("https://youtu.be/aqz-KE-bpKQ?si=abc", id, sizeof id) && !strcmp(id, "aqz-KE-bpKQ"));
 assert(yt_extract_video_id("https://youtube.com/shorts/9bZkp7q19f0", id, sizeof id) && !strcmp(id, "9bZkp7q19f0"));
 assert(!yt_extract_video_id("not a video id", id, sizeof id));

 char enc[128];
 assert(yt_url_encode("lofi hip hop 4k", enc, sizeof enc) && !strcmp(enc, "lofi+hip+hop+4k"));
 assert(yt_json_escape("lofi \"chill\" \\ 4k", enc, sizeof enc) && !strcmp(enc, "lofi \\\"chill\\\" \\\\ 4k"));

 /* 1. Direct YouTube Innertube (/youtubei/v1/search) response */
 const char *it_search =
  "{\"contents\":{\"twoColumnSearchResultsRenderer\":{\"primaryContents\":{\"sectionListRenderer\":{\"contents\":["
  "{\"videoRenderer\":{\"videoId\":\"rFZHOHl-L8A\",\"title\":{\"runs\":[{\"text\":\"Lofi Radio 24/7\"}]},\"longBylineText\":{\"runs\":[{\"text\":\"Lofi Girl\"}]}}},"
  "{\"videoRenderer\":{\"videoId\":\"n61ULEU7CO0\",\"title\":{\"runs\":[{\"text\":\"Best Lofi 2025\"}]},\"ownerText\":{\"runs\":[{\"text\":\"Chill Beats\"}]},\"lengthText\":{\"simpleText\":\"1:44:52\"}}},"
  "{\"videoRenderer\":{\"videoId\":\"rFZHOHl-L8A\",\"title\":{\"runs\":[{\"text\":\"Duplicate Should Skip\"}]}}}"
  "]}}}}}";
 char out[1024], fid[16], ftitle[80];
 int cnt = yt_parse_search_json(it_search, out, sizeof out, fid, sizeof fid, ftitle, sizeof ftitle);
 assert(cnt == 2);
 assert(!strcmp(fid, "rFZHOHl-L8A"));
 assert(!strcmp(ftitle, "Lofi Radio 24/7"));
 assert(strstr(out, "Lofi Radio 24/7|Lofi Girl • LIVE|rFZHOHl-L8A\n") != NULL);
 assert(strstr(out, "Best Lofi 2025|Chill Beats • 1:44:52|n61ULEU7CO0\n") != NULL);

 char ids[YT_MAX_RESULTS][12];
 assert(yt_extract_result_ids(out, ids) == 2);
 assert(!strcmp(ids[0], "rFZHOHl-L8A") && !strcmp(ids[1], "n61ULEU7CO0"));

 /* 2. Invidious search fallback */
 const char *inv_search =
  "["
  "{\"type\":\"video\",\"title\":\"Lofi Radio | Live\",\"videoId\":\"jfKfPfyJRdk\",\"author\":\"Lofi Girl\",\"lengthSeconds\":0},"
  "{\"type\":\"video\",\"title\":\"Big Buck Bunny\",\"videoId\":\"aqz-KE-bpKQ\",\"author\":\"Blender\",\"lengthSeconds\":634}"
  "]";
 cnt = yt_parse_search_json(inv_search, out, sizeof out, fid, sizeof fid, ftitle, sizeof ftitle);
 assert(cnt == 2);
 assert(!strcmp(fid, "jfKfPfyJRdk"));
 assert(!strcmp(ftitle, "Lofi Radio  Live"));
 assert(strstr(out, "Lofi Radio  Live|Lofi Girl • LIVE|jfKfPfyJRdk\n") != NULL);
 assert(strstr(out, "Big Buck Bunny|Blender • 10:34|aqz-KE-bpKQ\n") != NULL);

 /* 3. Piped search fallback */
 const char *piped_search =
  "{\"items\":[{\"url\":\"/watch?v=dQw4w9WgXcQ\",\"title\":\"Rick Astley\",\"uploaderName\":\"Rick\",\"duration\":213}]}";
 cnt = yt_parse_search_json(piped_search, out, sizeof out, fid, sizeof fid, ftitle, sizeof ftitle);
 assert(cnt == 1 && !strcmp(fid, "dQw4w9WgXcQ"));
 assert(strstr(out, "Rick Astley|Rick • 3:33|dQw4w9WgXcQ\n") != NULL);

 /* 4. Direct YouTube Innertube (/youtubei/v1/player) progressive MP4 */
 const char *it_player =
  "{\"streamingData\":{\"formats\":[{\"itag\":18,\"url\":\"https:\\/\\/rr1.googlevideo.com\\/videoplayback?id=1\\u0026itag=18\"}],\"adaptiveFormats\":[]},"
  "\"videoDetails\":{\"videoId\":\"dQw4w9WgXcQ\",\"title\":\"Never Gonna\",\"author\":\"Rick Astley\"}}";
 char mp4[512], title[80], author[64];
 assert(yt_parse_video_stream(it_player, mp4, sizeof mp4, title, sizeof title, author, sizeof author));
 assert(!strcmp(mp4, "https://rr1.googlevideo.com/videoplayback?id=1&itag=18"));
 assert(!strcmp(title, "Never Gonna") && !strcmp(author, "Rick Astley"));

 /* 5. Innertube live HLS fallback */
 const char *it_live =
  "{\"streamingData\":{\"hlsManifestUrl\":\"https:\\/\\/manifest.googlevideo.com\\/live.m3u8\"},"
  "\"videoDetails\":{\"title\":\"Live Stream\",\"author\":\"News\"}}";
 assert(yt_parse_video_stream(it_live, mp4, sizeof mp4, title, sizeof title, author, sizeof author));
 assert(!strcmp(mp4, "https://manifest.googlevideo.com/live.m3u8"));
 assert(!strcmp(title, "Live Stream") && !strcmp(author, "News"));

 /* 6. Invidious video stream fallback */
 const char *inv_video =
  "{\"title\":\"Big Buck Bunny\",\"author\":\"Blender\",\"formatStreams\":["
  "{\"url\":\"https:\\/\\/video.example.com\\/play?id=1\\u0026itag=18\",\"type\":\"video/mp4\"}]}";
 assert(yt_parse_video_stream(inv_video, mp4, sizeof mp4, title, sizeof title, author, sizeof author));
 assert(!strcmp(mp4, "https://video.example.com/play?id=1&itag=18"));
 assert(!strcmp(title, "Big Buck Bunny") && !strcmp(author, "Blender"));

 /* 7. Piped video stream fallback (skips videoOnly:true, picks videoOnly:false) */
 const char *piped_video =
  "{\"title\":\"Demo\",\"uploader\":\"Chan\",\"videoStreams\":["
  "{\"url\":\"https://cdn.example/only.mp4\",\"videoOnly\":true},"
  "{\"url\":\"https://cdn.example/muxed.mp4\",\"videoOnly\":false}]}";
 assert(yt_parse_video_stream(piped_video, mp4, sizeof mp4, title, sizeof title, author, sizeof author));
 assert(!strcmp(mp4, "https://cdn.example/muxed.mp4"));
 assert(!strcmp(title, "Demo") && !strcmp(author, "Chan"));

 /* 8. Long >1100-byte googlevideo URL and adaptiveFormats video/mp4 fallback */
 char long_json[2500], long_mp4[2048];
 char pad[1200];
 memset(pad, 'a', sizeof pad - 1);
 pad[sizeof pad - 1] = 0;
 snprintf(long_json, sizeof long_json,
          "{\"streamingData\":{\"formats\":[],\"adaptiveFormats\":["
          "{\"mimeType\":\"video/mp4; codecs=avc1\",\"url\":\"https://rr1.googlevideo.com/videoplayback?sig=%s&itag=136\"}]},"
          "\"videoDetails\":{\"title\":\"Long URL\",\"author\":\"Tube\"}}",
          pad);
 assert(yt_parse_video_stream(long_json, long_mp4, sizeof long_mp4, title, sizeof title, author, sizeof author));
 assert(strlen(long_mp4) > 1200);
 assert(!strcmp(title, "Long URL"));

 /* 9. Playability diagnostics extraction */
 char why[128];
 assert(yt_extract_playability("{\"playabilityStatus\":{\"status\":\"LOGIN_REQUIRED\",\"reason\":\"Sign in to confirm\"}}", why, sizeof why));
 assert(strstr(why, "LOGIN_REQUIRED") && strstr(why, "Sign in"));

 /* 10. Audio-only fallback stream extraction for audio-only Cast speakers */
 const char *it_audio =
  "{\"streamingData\":{\"formats\":[{\"itag\":18,\"url\":\"https://rr1.googlevideo.com/videoplayback?itag=18&mime=video%2Fmp4\"}],"
  "\"adaptiveFormats\":[{\"itag\":136,\"mimeType\":\"video/mp4\",\"url\":\"https://rr1.googlevideo.com/videoplayback?itag=136&mime=video%2Fmp4\"},"
  "{\"itag\":140,\"mimeType\":\"audio/mp4; codecs=mp4a.40.2\",\"url\":\"https://rr1.googlevideo.com/videoplayback?itag=140\\u0026mime=audio%2Fmp4\"}]}}";
 char aud[512];
 assert(yt_parse_audio_stream(it_audio, aud, sizeof aud));
 assert(!strcmp(aud, "https://rr1.googlevideo.com/videoplayback?itag=140&mime=audio%2Fmp4"));

 /* Only complete URLs can be handed to the media worker. */
 const char *pretty =
  "{ \"playabilityStatus\" : { \"status\" : \"LOGIN_REQUIRED\", \"reason\" : \"Sign in\" } }";
 assert(yt_extract_playability(pretty, why, sizeof why));
 assert(!strcmp(why, "LOGIN_REQUIRED: Sign in"));
 const char *spaced =
  "{ \"streamingData\" : { \"formats\" : [ { \"url\" : \"https://cdn.example/demo.mp4\" } ] } }";
 assert(yt_parse_video_stream(spaced, mp4, sizeof mp4, title, sizeof title, author, sizeof author));
 assert(!strcmp(mp4,"https://cdn.example/demo.mp4"));
 assert(!yt_parse_video_stream(long_json, mp4, sizeof mp4, title, sizeof title, author, sizeof author));
 const char *cut = "{\"streamingData\":{\"formats\":[{\"url\":\"https://cdn.example/truncated";
 assert(!yt_parse_video_stream(cut,mp4,sizeof mp4,title,sizeof title,author,sizeof author));
 const char *audio_only =
  "{\"streamingData\":{\"adaptiveFormats\":[{\"mimeType\":\"audio/mp4\",\"url\":\"https://cdn.example/audio\"}]}}";
 assert(!yt_parse_video_stream(audio_only,mp4,sizeof mp4,title,sizeof title,author,sizeof author));
 assert(yt_parse_audio_stream(audio_only,aud,sizeof aud));

 const char *mixed =
  "{\"streamingData\":{\"adaptiveFormats\":[{\"url\":\"https://cdn.example/audio\",\"mimeType\":\"audio/mp4\"},"
  "{\"mimeType\":\"video/mp4\",\"signatureCipher\":\"not-a-direct-url\"}]},"
  "\"thumbnail\":{\"url\":\"https://cdn.example/image.jpg\"}}";
 assert(!yt_parse_video_stream(mixed,mp4,sizeof mp4,title,sizeof title,author,sizeof author));
 assert(yt_parse_audio_stream(mixed,aud,sizeof aud)&&!strcmp(aud,"https://cdn.example/audio"));

 const char *compatible =
  "{\"streamingData\":{\"formats\":["
  "{\"mimeType\":\"audio/mp4\",\"url\":\"https://cdn.example/a\"},"
  "{\"mimeType\":\"video/mp4; codecs=av01\",\"width\":320,\"url\":\"https://cdn.example/av1\"},"
  "{\"mimeType\":\"video/mp4; codecs=avc1\",\"width\":1280,\"url\":\"https://cdn.example/large\"},"
  "{\"mimeType\":\"video/mp4; codecs=avc1\",\"width\":320,\"url\":\"https://cdn.example/sd\"},"
  "{\"mimeType\":\"video/mp4; codecs=avc1\",\"width\":640,\"url\":\"https://cdn.example/md\"}]}}";
 assert(yt_parse_video_stream_ex(compatible,mp4,sizeof mp4,title,sizeof title,author,sizeof author,640));
 assert(!strcmp(mp4,"https://cdn.example/md"));
 assert(yt_parse_video_stream_ex(compatible,mp4,sizeof mp4,title,sizeof title,author,sizeof author,426));
 assert(!strcmp(mp4,"https://cdn.example/sd"));
 const char *only_av1 =
  "{\"streamingData\":{\"adaptiveFormats\":[{\"mimeType\":\"video/mp4; codecs=av01\","
  "\"url\":\"https://cdn.example/av1\"}]}}";
 assert(!yt_parse_video_stream(only_av1,mp4,sizeof mp4,title,sizeof title,author,sizeof author));
 puts("PASS: yt-client (Innertube search/player + adaptive/long URL + audio fallback + playability diag + Invidious/Piped)");
 return 0;
}
'''

def main():
    with tempfile.TemporaryDirectory(prefix='pd10-yt-client-') as td:
        src = pathlib.Path(td) / 'test.c'
        exe = pathlib.Path(td) / 'test'
        src.write_text(TEST_C)
        compilers = [shlex.split(os.environ['CC'])] if os.environ.get('CC') else [['cc'], ['clang'], ['gcc']]
        for cc in compilers:
            subprocess.run([*cc, '-O2', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT), str(src), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
    # Regression guard: yt-ui.h must copy query before updating yt_query (no self-aliasing snprintf),
    # and nano-net.c must not use strtok_r("\n") for yt-request.txt (which skips empty lines).
    yt_ui = (ROOT.parent / 'home' / 'yt-ui.h').read_text()
    assert 'char qbuf[192];' in yt_ui and 'yt_write_request("search", qbuf);' in yt_ui
    net_c = (ROOT / 'nano-net.c').read_text()
    assert 'next_ipc_line(&cur)' in net_c
    assert 'strtok_r(req,"\\n"' not in net_c
    print('PASS: yt-ui self-alias and nano-net empty-line IPC guards verified')

if __name__ == '__main__':
    main()
