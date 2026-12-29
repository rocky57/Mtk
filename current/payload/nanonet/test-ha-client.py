#!/usr/bin/env python3
"""Host regression tests for current/payload/nanonet/ha-client.h."""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent

TEST_C = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ha-client.h"

int main(void) {
 /* Host / token / entity validation (reject CRLF & injection) */
 assert(ha_host_ok("pliki"));
 assert(ha_host_ok("pliki.local"));
 assert(ha_host_ok("192.168.1.50"));
 assert(!ha_host_ok(""));
 assert(!ha_host_ok("pliki\r\nX-Inject: 1"));
 assert(!ha_host_ok("pliki:8123"));

 assert(ha_token_ok("eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.abc_123-XYZ"));
 assert(!ha_token_ok(""));
 assert(!ha_token_ok("tok with space"));
 assert(!ha_token_ok("tok\r\nEvil: 1"));

 assert(ha_entity_ok("light.salon_1"));
 assert(ha_entity_ok("scene.wieczor"));
 assert(!ha_entity_ok("light."));
 assert(!ha_entity_ok(".salon"));
 assert(!ha_entity_ok("light.salon\n"));
 assert(!ha_entity_ok("light/salon"));

 /* HTTP status parsing */
 assert(ha_parse_http_status("HTTP/1.1 200 OK\r\n\r\n") == 200);
 assert(ha_parse_http_status("HTTP/1.0 401 Unauthorized\r\n") == 401);
 assert(ha_parse_http_status("HTTP/1.1 500 Internal\r\n") == 500);
 assert(ha_parse_http_status("GARBAGE") == 0);

 /* JSON state parsing: filter domains, friendly_name, unit_of_measurement, \u00b0 */
 const char *resp =
  "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
  "["
  "{\"entity_id\":\"sun.sun\",\"state\":\"above_horizon\",\"attributes\":{\"friendly_name\":\"Sun\"}},"
  "{\"entity_id\":\"person.jan\",\"state\":\"home\",\"attributes\":{\"friendly_name\":\"Jan\"}},"
  "{\"entity_id\":\"light.salon\",\"state\":\"on\",\"attributes\":{\"friendly_name\":\"Lampa Salon\"}},"
  "{\"entity_id\":\"sensor.temp_salon\",\"state\":\"22.4\",\"attributes\":{\"unit_of_measurement\":\"\\u00b0C\",\"friendly_name\":\"Temp | Salon\"}},"
  "{\"entity_id\":\"climate.biuro\",\"state\":\"heat\",\"attributes\":{\"friendly_name\":\"Ogrzewanie Biuro\"}},"
  "{\"entity_id\":\"switch.ekspres\",\"state\":\"off\",\"attributes\":{}},"
  "{\"entity_id\":\"scene.film\",\"state\":\"scening\",\"attributes\":{\"friendly_name\":\"Tryb Film\"}},"
  "{\"entity_id\":\"camera.podjazd\",\"state\":\"streaming\",\"attributes\":{\"friendly_name\":\"Kamera Podjazd\"}}"
  "]";

 char out[2048];
 int cnt = ha_parse_states(resp, out, sizeof out);
 assert(cnt == 6);
 assert(strstr(out, "sun.sun") == NULL);
 assert(strstr(out, "person.jan") == NULL);
 /* camera.* must be prioritized first on the list */
 assert(strncmp(out, "camera.podjazd|Kamera Podjazd|streaming\n", 40) == 0);
 assert(strstr(out, "light.salon|Lampa Salon|on\n") != NULL);
 assert(strstr(out, "sensor.temp_salon|Temp  Salon|22.4 \xc2\xb0""C\n") != NULL);
 assert(strstr(out, "climate.biuro|Ogrzewanie Biuro|heat\n") != NULL);
 assert(strstr(out, "switch.ekspres|switch.ekspres|off\n") != NULL);
 assert(strstr(out, "scene.film|Tryb Film|scening\n") != NULL);

 /* HTTP request building: GET, POST toggle, POST scene/turn_on */
 char req[1536];
 assert(ha_build_http_req("refresh", "pliki", "8123", "SecretTok123", "", req, sizeof req) > 0);
 assert(strstr(req, "GET /api/states HTTP/1.1\r\nHost: pliki:8123\r\nAuthorization: Bearer SecretTok123\r\n") != NULL);

 assert(ha_build_http_req("toggle", "192.168.1.10", "8123", "SecretTok123", "light.salon", req, sizeof req) > 0);
 assert(strstr(req, "POST /api/services/light/toggle HTTP/1.1\r\n") != NULL);
 assert(strstr(req, "{\"entity_id\":\"light.salon\"}") != NULL);

 assert(ha_build_http_req("toggle", "pliki", "8123", "", "scene.film", req, sizeof req) > 0);
 assert(strstr(req, "POST /api/services/scene/turn_on HTTP/1.1\r\n") != NULL);
 assert(strstr(req, "Authorization:") == NULL);

 assert(ha_build_http_req("camera", "pliki", "8123", "SecretTok123", "camera.podjazd", req, sizeof req) > 0);
 assert(strstr(req, "GET /api/camera_proxy/camera.podjazd HTTP/1.1\r\nHost: pliki:8123\r\nAuthorization: Bearer SecretTok123\r\n") != NULL);
 assert(ha_build_http_req("camera", "pliki", "8123", "SecretTok123", "light.salon", req, sizeof req) > 0); /* falls back to states for non-camera */
 assert(strstr(req, "GET /api/states HTTP/1.1\r\n") != NULL);

 puts("PASS: ha-client (validation, HTTP status, JSON filter+friendly_name+unit, toggle/scene reqs)");
 return 0;
}
'''

def main():
    with tempfile.TemporaryDirectory(prefix='pd10-ha-client-') as td:
        src = pathlib.Path(td) / 'test.c'
        exe = pathlib.Path(td) / 'test'
        src.write_text(TEST_C)
        for cc in ('cc', 'clang', 'gcc'):
            subprocess.run([cc, '-O2', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT), str(src), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

if __name__ == '__main__':
    main()
