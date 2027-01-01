# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-01b5529b`, `b458-70069cf`)**:
  - **DONE**: `MIC_TEST PASS frames=32000 peak=658 nonzero=63928` w `audio-test-mic.txt`, `awb_cur` przesuwa się w tempie 16 kHz stereo (`64000 B/s`), `top=80000000`, `dac0=00011041`, `ul_src0=000a0001`.
- **Stan modułu**: Odtwarzanie PCM, wzmacniacz oraz mikrofon (AWB DRAM DMA + analogowy tor ABB `LADIN_Microphone1`) działają sprzętowo na PD10.
- **Następny krok**: Brak — moduł gotowy.
