# 작업 기록

## 2026-11-25 — M0 준비 중

- 첨부 사양서를 확인하고 ESP32-P4 / ESP-IDF v5.4.3 프로젝트를 구성했습니다.
- 추가 파일: 프로젝트/컴포넌트 CMake, IDF 매니페스트, Kconfig,
  진단용 `main.c`, 빌드 기본값, Git 제외 규칙, README와 보드 확인표.
- 진단 코드는 칩 리비전, 플래시 크기, 초기화된 PSRAM 힙을 출력합니다.
- 사용자 이미지에서 GUITION JC8012P4A1을 식별하고 제품 PDF와 LVGL 9 예제를 확보했습니다.
  JD9365/GSL3680/ES8311 및 C6 SDIO 구성을 자료에서 확인했습니다.
  출처와 자료상의 핀맵은 `docs/hardware.md`에 기록했습니다.
- 사용자 USB 장치는 클라우드에 노출되어 있지 않아 플래시/실기 검증은 미실행입니다.
- 빌드 검증: ESP-IDF v5.4.3의 `idf.py build` 통과, ESP32-P4 바이너리 생성.
  Python 의존성 `pip check`와 설치 스크립트 재실행 및 반복 빌드도 통과했습니다.
  별도 빌드 폴더와 새 sdkconfig를 사용한 기본 설정 빌드도 통과했습니다.
- 공식 Python constraints 호스트가 403을 반환하여 지원되는 `--no-constraints`로 설치했습니다.
  현재 설치 버전은 클라우드 재사용 설정에서 별도로 고정합니다.
- M0 완료 조건인 가로 화면 글자 표시와 터치 좌표 로그는 아직 확인하지 못했습니다.
  M1 이후 작업은 M0 검증 뒤 진행합니다.
- 사용자 PC가 macOS임을 확인하고 `docs/macos.md`에 로컬 포트 조회,
  읽기 전용 플래시 정보 확인 및 향후 업로드 절차를 정리했습니다.
- 클라우드 설정 초안에 `install_script`와 `start_skill`을 저장했습니다.
  사용자 환경 설정에서 검토·저장 후 게시가 필요하며, 게시 및 새 작업 복원은 미검증입니다.

## 2026-11-25 — M0 실기 진행 (Mac, ESP-IDF v5.5.5)

**바뀐 파일**
- ESP-IDF v5.5.5를 `~/esp/esp-idf`에 설치(ESP32-P4 v3.2 대응). `sdkconfig.defaults`를 16MB 플래시,
  32MB PSRAM 200MHz, `ESP32P4_SELECTS_REV_LESS_V3=n`, LVGL 설정으로 교체. `partitions.csv` 추가(앱 6MB, 저장소 9MB).
- `components/board/`: 보드 초기화(D-PHY LDO → DSI → JD9365 → LVGL 포트, GSL3680 터치, 백라이트 PWM).
  핀·DSI 속도·회전·터치 미러는 모두 Kconfig 항목(기본값은 제조사 자료 값).
- `components/esp_lcd_jd9365/`, `components/esp_lcd_touch_gsl3680/`: 제조사 데모에서 가져옴. 출처·라이선스는
  `components/THIRD_PARTY.md`(gsl_point_id.c는 GPL-2.0+ 표기 → 배포 시 검토 필요).
- 터치 드라이버 수정: 24바이트 스택 버퍼에 44바이트를 읽던 오버플로, 손가락 수 상한 미검사, 잘못된 "failed" 로그.
- `main/main.c`: M0 화면(제목, 네 구석 표시, 터치 좌표 라벨, 터치 위치 빨간 점, 터치 좌표 시리얼 로그).
- 의존성: LVGL 9.4.0, esp_lvgl_port 2.9.0(LVGL ≥9.3 필요), esp_lcd_touch 1.2.1.

**확인한 내용**
- `idf.py build` 통과(프로젝트 코드 경고 없음).
- 플래시 전 16MB 전체 백업: `backup/factory_flash_16MB.bin`(Git 제외), SHA-256은 `backup/SHA256SUMS`,
  칩과 `verify_flash` 일치 확인. 이후 이 백업으로 기본 펌웨어 복원도 성공.
- 부팅: PSRAM 32MB @200MHz, 칩 v3.2, 플래시 16MB(Boya) 확인.
- `MIPI_DSI_PHY_CLK_SRC_DEFAULT`(PLL_F20M)는 v3.x에서 abort → `phy_clk_src = 0`으로 수정.
- 패널 명령 경로 정상(LCD ID `93 65 04`), GSL3680 펌웨어 로드 정상, **터치 좌표 로그 확인**.
- **화면 영상은 실패**: 회전 없음, DSI 하드웨어 패턴, 프레임버퍼 직접 쓰기, 1500/1000 Mbps 모두에서
  회색 가로줄만 보임. 클럭 레인 HS 고정은 DSI 버스 초기화에서 멈춤.
- 기본 펌웨어(ESP-IDF v6.0.2, JD9365 드라이버 2.0.2) 복원 시 **화면은 나오지만 가로줄이 함께 보인다**고 사용자 확인.

**남은 문제**
- 기본 펌웨어에서도 줄이 보이므로 디스플레이 FPC 케이블 접촉/손상 등 하드웨어 문제 가능성이 높음.
  케이블 재장착 후 기본 펌웨어로 줄이 사라지는지 먼저 확인.
- 하드웨어가 정상이 되면 M0 펌웨어 재시험. 그래도 영상이 안 나오면 기본 펌웨어와 같은 ESP-IDF v6.0.2로 이전 검토.
- 현재 보드에는 **기본 펌웨어**가 들어 있음. M0 바이너리는 `idf.py -p /dev/cu.usbmodem83201 flash`로 다시 올림.
- 자가진단(`BOARD_DISPLAY_SELFTEST`)은 기본 켜짐 — 화면 확인 후 끌 것.
- M0 미완료: 가로 1280×800 글자 표시 미확인.
- 2026-11-25 추가: 디스플레이 FPC 케이블을 재장착한 뒤에도 기본 펌웨어에서 가로줄이 계속 보임(사용자 확인).
  패널·케이블·보드 커넥터 중 하드웨어 불량 가능성이 높음 → 판매처 문의/교환 검토.
  다만 기본 펌웨어는 줄과 함께 영상이 나오고 M0 펌웨어는 영상이 전혀 안 나오므로 소프트웨어 차이도 남아 있음.

## 2026-11-25 — M1 오디오 입력 ✅

**바뀐 파일**
- `components/level_meter/`: 순수 C. 20Hz 1차 DC 차단 필터 → 10ms 블록 RMS/피크 → dBFS.
  dBFS는 AES17 기준(풀스케일 사인 = 0 dBFS). 무음은 −120 dBFS로 고정.
- `components/audio_in/`: ES8311(esp_codec_dev 1.6.2, I2C 0x18) + I2S1 마스터(MCLK 13/BCLK 12/WS 10/DIN 11),
  48kHz 16bit 스테레오 수신 후 마이크 슬롯만 사용. 12초 링 버퍼(1.1MB, PSRAM), `audio_task`는 코어 1·높은 우선순위.
  `audio_ring.c`는 순수 C. 핀·샘플레이트·게인(24dB)·마이크 슬롯·링 길이는 Kconfig(*Audio input*).
- `test/`: 호스트 단위 테스트(`make -C test`) — 레벨 계산(0/−18 dBFS 사인, DC 제거, 20Hz 코너, 무음)과 링 버퍼(랩어라운드, 초과 쓰기).
- `main/main.c`: 0.2초마다 `mic rms / peak / 막대 / 다른 슬롯 / 블록 수 / 오류` 시리얼 출력.
  디버그 옵션 `MUSIC_DISPLAY_PCM_DUMP`(기본 끔): 10초마다 1초 원시 PCM을 16진수로 출력.
- `components/board/`: 백라이트 PWM 주파수를 Kconfig(`BOARD_BACKLIGHT_PWM_HZ`, 기본 50kHz)로 분리.
  디스플레이 자가진단은 기본 끔.

**확인한 내용**
- `idf.py build` 통과, 호스트 테스트 통과.
- 실기: 블록 100개/초, 읽기 오류 0. 마이크는 **왼쪽 슬롯**(오른쪽은 0).
- 조용할 때 약 −62 dBFS, 박수·말소리 −20 ~ −25 dBFS로 반응 → **M1 완료 기준 충족**.
- 제조사 값(20kHz) 백라이트 PWM이 마이크 입력에 −47 dBFS 20kHz 톤으로 섞이는 것을 원시 PCM 분석으로 확인.
  50kHz로 올린 뒤 80% 밝기에서도 바닥 잡음이 −62 dBFS로 PWM 없는 상태와 같아짐.

**남은 문제**
- 50kHz PWM에서 백라이트 밝기 조절이 정상인지는 화면 하드웨어 문제로 육안 확인 못 함.
- 0VU 기준(`vu_ref_dbfs`, 기본 −18) NVS 저장은 설정 화면(M4/M7)에서 구현.
- 마이크 게인 24dB에서 음악 재생 시 클리핑 여부는 M2에서 실제 음악으로 확인.
- 화면 영상 문제(M0)는 그대로 — 판매처 문의 또는 ESP-IDF v6.0.2 이전 검토.

## 2026-11-25 — M0 화면 원인 발견 (ESP-IDF v6.0.2)

**바뀐 파일**
- ESP-IDF v6.0.2를 `~/esp/esp-idf-v6.0`에 설치(제조사 펌웨어와 같은 버전). 이제 이것이 기본 빌드 환경:
  `idf.py -B build-idf6 -D SDKCONFIG=sdkconfig.idf6 build`. v5.5.5로도 빌드되지만 `dependencies.lock`은 6.0.2 기준.
- 직접 복사해 두었던 `components/esp_lcd_jd9365` 삭제 → 레지스트리 `espressif/esp_lcd_jd9365` 2.0.2 사용.
- `components/board/jc8012_panel_init.h`: 패널 초기화 명령표 2종.
  **factory**(기본) = 출하 펌웨어 백업의 flash 0x6b890에서 복원한 204개 명령. **demo** = 데모 저장소 표.
- `components/board`: DPI 설정을 직접 정의(`in_color_format`, `BOARD_DPI_CLOCK_MHZ` 기본 60),
  IDF 6에서는 `esp_lcd_dpi_panel_enable_dma2d()` 호출, 패널 행/열 반전 옵션(`BOARD_PANEL_FLIP_ROWS` 기본 켬, `_COLS`).
- `components/esp_lvgl_port/`: 2.9.0 사본. IDF 6.0.x의 DSI 콜백 이름(`on_refresh_done`)에 맞춰 두 줄 수정.
- `main/CMakeLists.txt`: IDF 6 GCC의 LVGL `-Wattributes` 경고를 LVGL에만 해제.
- `AGENTS.md`: 다른 코딩 에이전트(Codex)용 인수인계 문서.

**확인한 내용**
- IDF 6.0.2 + 데모 표: 여전히 줄만 보임 → IDF 버전이 원인이 아님.
- 출하 펌웨어 분석: 패널 명령표가 데모 표와 값이 다름(예: 0x01=0x44/0x39, 0x04=0x38/0x41, 0x18=0xAF/0xD7).
- **factory 표 적용 후 화면에 글자가 나옴**(가로줄은 제조사 펌웨어처럼 남아 있음). 마이크·터치도 IDF 6에서 정상.
- 화면이 좌우 거울상(TOP-LEFT가 오른쪽 위), 터치 점이 손가락과 다른 위치 → 행 반전(GS) 켠 빌드를 올렸으나 **결과 미확인**.

**남은 문제**
- 화면 방향 확인 → 터치 축 정렬(네 구석 터치 로그로) → M0 완료.
- 가로줄(하드웨어 의심). DPI 80MHz/레인 1000Mbps로 개선되는지 시험해 볼 수 있음.

## 2026-11-25 — 사진 판독에 따른 M0 반전 시험 및 M2 준비

**바뀐 파일**
- `sdkconfig.idf6`: 사용자 사진 `IMG_9536.HEIC`에서 좌우 거울상(왼쪽 위에 뒤집힌 TOP-RIGHT)을 확인.
  인수인계 절차대로 `BOARD_PANEL_FLIP_ROWS=n`, `BOARD_PANEL_FLIP_COLS=y`로 변경.
  회전(270도), 터치 미러, 픽셀 클럭/레인 속도는 기존 값 유지. 새 기본값으로 확정한 것은 아님.
- `components/level_meter/vu_motion.c`, `include/vu_motion.h`: 순수 C 2차 감쇠 모델의 해석해.
  omega=13.6, zeta=0.815로 99% 도달 약 300ms, 오버슈트 약 1.2%. 입력은 dB 비율이 아닌 선형 진폭.
- `components/ui/`: 크기를 받는 독립 아날로그 미터(CLASSIC_CREAM) 위젯.
  RGB565 눈금판/따뜻한 방사형 배경을 PSRAM에 캐시하고 바늘은 별도 LVGL 선으로 갱신.
- `main/main.c`, `main/Kconfig.projbuild`, `main/CMakeLists.txt`: `MUSIC_DISPLAY_DIAGNOSTICS` 옵션 추가(기본 켬).
  끄면 16ms 타이머로 모노 마이크 값을 두 미터에 동일하게 표시하는 M2 미리보기.
  현재 보드에는 계속 M0 진단 화면이 표시됨. M0 검증 전에 M2 완료를 선언하지 않음.
- `test/`: 30/60/1000Hz 스텝 응답, 상승 시간/오버슈트/복귀, 프레임 간격 변화, 잘못된 입력 테스트 추가.

**확인한 내용**
- ESP-IDF 6.0.2 전체 빌드 및 `/dev/cu.usbmodem83201` 업로드 통과, 기록 데이터 해시 검증 통과.
- 리셋 후 약 8초 로그: 1280×800 디스플레이 초기화, 터치 펌웨어 실행 정상, ES8311 48kHz 입력 정상.
  오디오 블록 약 100개/초, 읽기 오류 0. 화면 방향 자체는 시리얼로 확인할 수 없음.
- 일반 호스트 테스트 및 AddressSanitizer/UndefinedBehaviorSanitizer 테스트 통과.
- 아날로그 위젯은 전체 빌드에 포함해 컴파일됨. 비활성 M2 앱 분기도 같은 IDF 컴파일 옵션으로 별도 컴파일 통과.

**남은 문제**
- 반전 설정 변경 후 새 사진 필요. 정상 글자/네 구석 배치 확인 뒤 네 구석 터치 로그 수집 필요.
- 사진에서 가로줄은 계속 관찰됨. 제조사 펌웨어에서도 나타난 이력과 함께 하드웨어 가능성은 있으나 원인 확정 아님.
- M2 실제 표시/프레임 속도는 아직 미검증. 폰트, +구간 디자인과 보조 눈금 등 시각 다듬기도 남아 있음.
- M3~M7(디지털/테마/4개 화면/NVS/네트워크/곡 인식/가사/설정)은 아직 구현되지 않음.


## 2026-11-25 — M0 두 번째 사진: 상하 반전 수정 시험

- 사용자 사진 IMG_9537.HEIC: 열 반전만 켠 상태에서 글자 순서는 좌→우이나 글자 모양과 배치가 상하 반전. 사용자는 상하좌우 모두 반전으로 표현함. 가로줄도 지속 관찰됨.
- sdkconfig.idf6: BOARD_PANEL_FLIP_COLS=n으로 변경하여 행·열 반전 모두 끔. 회전 270도와 터치 미러는 유지.
- IDF 6.0.2 빌드 및 보드 업로드 성공, 기록 해시 검증 통과. 최신 화면 방향은 새 사진 확인 필요.
- M0 방향/터치 정렬과 M2 실기 확인은 여전히 미완료.


## 2026-11-25 — M0 세 번째 사진: 반전 해결, 화면 감김 확인

- IMG_9538.HEIC를 사진 방향에 맞춰 돌려 확인: 글자는 정상 방향이며 반전은 해결됨.
- TOP-RIGHT 옆 세로 경계 뒤에 TOP-LEFT가 보여 화면 가로 위치가 감기는 현상 관찰. 가로줄 지속. 네 구석 배치는 정상 아님.
- 인수인계의 소프트웨어 시험 후보에 따라 sdkconfig.idf6의 BOARD_DPI_CLOCK_MHZ를 60→80으로 변경. 행·열 반전은 모두 끔, 회전 270도, 레인 1500Mbps 및 터치 설정 유지.
- IDF 6.0.2 빌드/업로드 및 해시 검증 성공. 80MHz에서 화면 위치와 가로줄 개선 여부는 새 사진 필요.
- M0는 아직 미완료. 현재 설정을 정상 기본값으로 확정하지 않음.


## 2026-11-25 — M0 네 번째 사진: 80MHz 효과 및 1000Mbps 시험

- IMG_9539.HEIC: 정상 글자 방향 유지. 이전의 굵은 가로줄은 사진상 크게 줄었음. 촬영 조건 차이는 있어 정량적 개선으로 단정하지 않음.
- 오른쪽 세로 경계 뒤 TOP-LEFT가 나타나는 화면 가로 감김은 지속. 가로줄을 하드웨어 불량으로 확정할 수 없음.
- sdkconfig.idf6에서 BOARD_DSI_LANE_MBPS를 1500→1000으로 변경. DPI 80MHz, 반전 모두 끔, 회전/터치 설정 유지. 인수인계에 명시된 시험값 사용.
- IDF 6.0.2 빌드 및 업로드/기록 해시 검증 성공. 최신 화면 결과는 새 사진 확인 필요. M0 미완료.


## 2026-11-25 — M0 다섯 번째 사진: 직접 프레임버퍼로 경로 분리

- IMG_9540.HEIC: DPI 80MHz + DSI 1000Mbps에서도 오른쪽 세로 경계/화면 감김 지속. 굵은 가로줄은 60MHz 때보다 적음.
- `components/board/board.c`, `Kconfig`: BOARD_DISPLAY_RAW_SCAN_TEST(기본 끔) 추가. DPI 프레임버퍼에 CPU로 직접 RGB565 8색 막대를 쓰고 캐시 동기화. LVGL 디스플레이/회전/draw_bitmap/DMA2D 복사를 거치지 않음.
- `main/main.c`, `board.h`: 진단 모드에서 disp가 NULL임을 처리해 UI가 테스트 패턴을 덮지 않게 함. 오디오 입력은 유지.
- sdkconfig.idf6에서 진단 모드를 켜서 IDF 6.0.2 빌드/업로드/해시 검증 통과.
- 기대값: 가로 왼쪽부터 빨강/노랑/초록/청록/파랑/자홍/흰색/회색. 왼쪽 위 64px 흰 사각형, 오른쪽 아래 64px 검은 사각형.
- 새 사진에서 패턴도 감기면 패널/전송 경로, 패턴이 정상이라면 LVGL/회전/복사 경로를 조사. 아직 결과 미확인.
- 진단 후 BOARD_DISPLAY_RAW_SCAN_TEST를 반드시 끄고 M0 터치 검증을 재개할 것.


## 2026-11-25 — M0 직접 패턴 감김 확인 및 256줄 보정 시험

- IMG_9541.HEIC: LVGL 없는 직접 RGB565 패턴도 감김. 왼쪽이 노랑 일부로 시작하고 빨강 및 흰 모서리 표식은 오른쪽으로 이동. 약 256 native-row 순환 이동으로 추정. LVGL 회전/복사만의 문제는 아님.
- JD9365DA-H3 데이터시트 §10.2.17의 NORON(0x13)을 진단 모드에 추가하고 0x0D/0x0B 상태를 읽음. image/address 모두 0x00, NORON 전후 image=0x00. 명령 전후 실기 사진 비교는 안 됐으나 스크롤 상태 비트는 꺼져 있음.
- 문서: https://dl.espressif.com/AE/esp-iot-solution/JD9365DA-H3_DS_V0.01_20200819.pdf . 확장 타이밍 레지스터 값은 변경하지 않음.
- `components/board/display_scan.c`, `include/display_scan.h`: 순수 C RGB565 영역 복사와 순환 행 보정. `BOARD_PANEL_SCAN_OFFSET` 기본 0, 로컬 설정 256(사진 측정 기반 시험값). 직접 패턴과 일반 LVGL 모두 같은 출력 보정 지원.
- 일반 LVGL은 보정 옵션이 켜지면 별도 보드 flush에서 회전 후 동기 CPU 복사/캐시 동기화를 완료하고 flush-ready 한 번 호출. 원본 const area는 보존. 기존 DMA2D 비동기 복사를 우회하므로 성능은 재측정 필요.
- `test/`: 순환 경계/부분 영역/stride/잘못된 입력 시 무변경 테스트 추가. 일반 테스트 및 ASan/UBSan 검사 통과.
- 256줄 보정 8색 진단 펌웨어의 IDF 6.0.2 전체 빌드/보드 업로드/해시 검증 통과. 새 사진으로 빨강 막대/흰 사각형이 왼쪽 위로 돌아왔는지 확인 필요.
- 보정은 원인 해결로 확정하지 않으며 M0 완료도 아님. 실제 패널 초기화/타이밍의 근본 원인은 미확인. 현재는 원시 패턴 모드라 터치 없음.


## 2026-11-25 — 빈 화면 회귀: 마지막 정상 표시 설정으로 복구

- 사용자 보고: NORON 진단 명령 및 256줄 보정 추가 이후 화면이 나오지 않음.
- 실패 상태 부팅 로그: 패널 ID 93 65 04, NORON 전후 image=0x00, 원시 패턴 준비 완료, 마이크 정상. crash/panic은 수집 구간에 없음. 로그가 정상이라고 화면 성공으로 간주할 수 없음.
- `components/board/board.c`에서 추가했던 NORON 명령/상태 읽기 블록 제거. `sdkconfig.idf6`에서 BOARD_PANEL_SCAN_OFFSET=0으로 복구. 80MHz/1000Mbps/반전 없음/직접 8색 패턴은 유지하여 IMG_9541 당시 표시 경로로 복귀.
- IDF 6.0.2 빌드/업로드/기록 해시 검증 통과. 실제 화면 복구는 아직 사용자 확인 필요.
- NORON과 보정을 함께 추가했으므로 원인을 어느 한쪽으로 단정하지 않음. 기본 꺼진 보정 코드는 실기 미검증/회귀 관련 후보이며 다시 적용하기 전에 변경을 하나씩 분리해야 함.


## 2026-11-25 — 화면 복구 확인, 보정만 단독 시험

- 사용자가 “다시 보여”라고 보정 없음/NORON 없음 8색 패턴의 화면 복구 확인.
- 확인된 복구 펌웨어의 앱/부트로더/파티션 바이너리와 설정을 현재 채팅 작업 폴더 work/recovery-8band-confirmed에 보관. 제조사 플래시 백업은 변경하지 않음.
- sdkconfig.idf6에서 BOARD_PANEL_SCAN_OFFSET=256만 변경. NORON 및 상태 읽기 코드는 계속 삭제 상태. 나머지 설정 유지.
- IDF 6.0.2 빌드/업로드/기록 해시 검증 통과. 화면 표시와 빨강/흰 표식 위치는 새 사진으로 확인 필요.
- 이전 빈 화면의 원인 확정 및 M0 완료 선언은 보류.


## 2026-11-25 — 보정 원시 패턴 정상 확인, M0 일반 UI 복귀

- IMG_9542.HEIC: 256줄 보정만 적용한 직접 패턴은 빨강/노랑/초록/청록/파랑/자홍/흰색/회색 정상 순서. 흰 모서리 표식 왼쪽 위, 검은 표식 오른쪽 아래. 원시 패턴의 화면 감김은 보정 성공.
- 오른쪽 약 80% 지점의 가는 검은 세로선 및 미세한 가로줄은 지속. 근본 패널 초기화/타이밍 문제 해결로 선언하지 않음.
- 사진 검증된 보정 원시 패턴 바이너리/설정을 현재 채팅 work/recovery-8band-calibrated에 별도 보관.
- sdkconfig.idf6: BOARD_DISPLAY_RAW_SCAN_TEST=n으로 변경해 M0 글자/터치 UI 복귀. offset=256과 80MHz/1000Mbps, 반전 없음 유지.
- IDF 6.0.2 빌드/업로드/해시 검증 통과. 리셋 후 약 6초 로그: Software scan-origin calibration 256, Display 1280x800 touch ok, M0 ready, 마이크 48kHz. 수집 구간에 거부된 scan rectangle/캐시 오류/crash 로그 없음.
- 일반 UI 화면 사진, 손가락-빨간 점 정렬과 네 구석 좌표는 여전히 확인 필요. M0 완료 선언 보류.


## 2026-11-25 — 일반 UI 보정 확인, 터치 두 축 정렬 시험

- IMG_9543.HEIC: TOP-LEFT 왼쪽 위, TOP-RIGHT 오른쪽 위, 글자 정상 방향 및 중앙 배치. 일반 LVGL에도 256줄 보정이 적용된 것을 확인. 오른쪽 세로선 지속.
- 손가락은 화면 왼쪽 위쪽(대략 x=180,y=310)에 있는데 빨간 점은 오른쪽 아래이고 표시 좌표 x=1100,y=487. 두 논리 축 모두 반전된 형태로 판단.
- sdkconfig.idf6의 BOARD_TOUCH_MIRROR_X를 n→y, BOARD_TOUCH_MIRROR_Y를 y→n으로 변경. 네이티브 좌표 두 축을 함께 뒤집어 가로 UI에서의 180도 터치 오정렬을 바로잡는 시험. 디스플레이/출력 보정 설정은 유지.
- ESP-IDF 6.0.2 빌드/업로드/기록 해시 검증 성공. 수정 후 손가락/점 일치와 네 구석 좌표는 사용자 실기 확인 필요. M0는 터치 검증 대기.


## 2026-11-25 — M0 확인 완료, M2 실기 및 감도 조정

- IMG_9544.HEIC: 손가락 끝과 빨간 점 일치, 표시 좌표 (115,370). 일반 UI 방향/모서리 배치는 정상.
- 준비 응답 후 네 모서리 로그 수집: 왼쪽 위 (78,133), 오른쪽 위 (1206,80), 오른쪽 아래 (1198,725), 왼쪽 아래 (83,723). 화면 안쪽을 누른 값으로 방향 확인, 정밀 오차 측정은 아님. M0 완료 기준 확인. 세로선/미세 가로줄은 잔여 문제.
- 검증된 보드 설정을 sdkconfig.defaults에 기록. 정상 M0 바이너리는 현재 채팅 work/recovery-ui-aligned에 보관.
- `components/ui/analog_meter.c`: 작은 눈금 글자, 빨간 과부하 호, 0~100 보조 눈금 추가. `main/main.c`: M2 활성화 및 LV_EVENT_RENDER_READY 기반 렌더링 속도 로그 추가.
- 실기 24초 수집: 약 33.9~34.3fps, 바늘 갱신도 동일. 사용자 “반응하는데”로 소리 반응 확인. M2 최소 30fps 충족. 300ms/약 1.2% 오버슈트는 기존 순수 C 테스트 통과.
- `main/Kconfig.projbuild`: MUSIC_DISPLAY_VU_REF_DBFS 추가(사양 기본 -18). 사용자 요청에 따라 로컬/defaults -30으로 높인 감도를 다시 -27로 3dB 낮춤. -18 대비 최종 +9dB 표시 감도. 마이크 ADC 게인 24dB 유지.
- -30 설정 부팅 로그 약 33fps. -27 변경 IDF 6.0.2 빌드/업로드/해시 검증 통과. NVS 조정은 M4/M7에서 구현 예정.
- M3~M7은 미구현. 전체 프로젝트 완료로 표시하지 않음.


## 2026-11-25 — M3 미터/한글, M4 화면/NVS, M5~M6 실제 곡·가사 연결

**변경**
- 아날로그 5종 팔레트, LED 3종/36세그먼트/1.5초 피크 홀드 및 약 20dB/s 하강, 두 번 탭/세로 밀기/버튼 전환. 한글 TinyTTF/OFL 폰트와 재생성 스크립트 추가.
- 4개 화면, 좌우 밀기/하단 이동 버튼, 가사 강조/240ms 이동 애니메이션과 앨범 색상 배경.
- NVS 설정/USB 비밀값 프로비저닝 및 공개 설정 명령. 감도/가사 지연/인식 간격/자동 인식/밝기/미리보기/Wi-Fi/AudD 설정. 미리보기는 직접 작성한 문구로 실제 인식과 구분.
- C6 Wi-Fi/SNTP, AudD 최근 8초 16kHz WAV multipart 요청, LRCLIB 정밀 조회→검색, LRC 다중 태그/offset/일반 가사, 최근 20곡 PSRAM 캐시, 하드웨어 JPEG 아트 디코딩과 UI 소유권 큐 구현.

**검증**
- IMG_9545에서 한글/LED 배치 확인, 스타일/테마 이벤트 로그 확인. 세그먼트 전체 갱신을 변경분 갱신으로 바꿔 약 10~11fps→48~50fps 개선.
- 일반/ASan/UBSan 호스트 테스트 통과. WAV alias 억제/DC/44.1·48kHz/협력적 callback, LRC 정렬/다중 태그/offset/UTF-8/잘린 태그, 디지털 attack/release/hold 검증.
- NVS 자격 증명 저장 ACK, Wi-Fi IP 확인. 비밀값은 로그에 노출하지 않음. C6 펌웨어는 미변경.
- 최초 WAV double 연산에서 IDLE0 watchdog 발생 → float 경로/512출력 샘플 단위 yield로 개선. 이후 수집 구간 watchdog 없음.
- 최초 GTS cross-signed 체인 검증 실패 → IDF 정식 cross-signed 검증 기능 활성화. TLS 검증 우회 없이 AudD HTTP 200, Recognition succeeded; lyrics=synced, Album art decoded 400×400 확인.
- 재시작 후 screen=3/style=0/theme=1 유지 로그 및 USB GET_SETTINGS 확인. 범위 밖 10001ms 지연 요청 거부, 저장된 1000ms 유지 확인.

## 2026-11-25 — 사용자 싱크 보정, 재인식 버튼/집중 표시

- 사용자: 가사가 빠름. +1000ms 적용 후 늦다고 했다가 빠르다고 정정. +500ms 상태에서 ‘약 2초 이상 먼저’라고 하여 현재 **+2500ms** 적용/GET_SETTINGS 확인. 감도 -27dBFS 유지. 최종 ±0.5초 청취 검증은 아직.
- 메인 상단 ‘다시 인식’ 버튼 추가. 처리 중 비활성화/문구 변경.
- 마지막 터치 후 10초에 보조 UI를 0.9초 fade-out. 제목/앨범 아트는 유지하도록 최신 사용자 요구 반영. 미터/가사도 유지. 터치 시 0.2초 복구, 첫 깨우기 터치의 버튼/제스처 실행 방지. 설정 화면은 제외. 디버그 FPS 오버레이 제거.
- IDF 6.0.2 빌드/업로드/해시 검증 통과. 최신 로그에서 Idle fade 및 Auxiliary controls restored 확인. 화면 사진과 실제 재인식 버튼 사용의 최종 시각 검증 요청 중.
- 남은 문제: 기존 패널 세로선/미세 가로줄, 최종 싱크 미세 조정, 모든 테마/화면/오류/장시간 안정성 실기 회귀, 야간 밝기 등의 선택 기능. 전체 제품 완성으로 과장하지 않음.

## 2026-11-25 — IMG_9546: 응답 수신 회귀 수정

- 사진에서 제목/아트/미터/재인식 버튼은 표시되나 인식 서버 연결 실패/가사 없음 상태 관찰. 사용자가 터치 직후 찍은 사진이라고 확인하여 버튼 표시는 숨김 실패로 판단하지 않음.
- AudD의 수동 read/완료 판정을 표준 esp_http_client_perform + 용량 제한 이벤트 버퍼로 교체. 업로드/응답은 PSRAM, 토큰 포함 업로드 메모리는 사용 후 지움. TLS 검증 유지.
- LRCLIB fallback의 ASCII 대소문자 비교 개선.
- IDF 6.0.2 빌드/업로드/해시 검증 통과. 실기: AudD HTTP 200 / 4862 bytes / ESP_OK, LRCLIB HTTP 200 / 10691 bytes, 시간 가사 및 400×400 JPEG 아트 성공.
- 10초 idle fade 로그 정상. 최신 숨김 상태 사진은 아직 필요. 지연 +2500ms/감도 -27dBFS 유지.

## 후속 — IMG_9547, 가사 종료·수동 예약·앨범 아트

- 사진에서 가사가 존재하나 마지막 빈 줄에 ‘가사 정보 없음’으로 표시되는 것을 확인. 가사 집중 화면은 표지 없이 대표색 배경만 표시하던 구현이었음.
- `lrc_end_ms`: 마지막 빈 시간 태그 또는 마지막 실가사 +5초(곡 길이 상한)로 종료 시점 계산. 종료 시 다음 곡 요청을 즉시 예약. 이전 곡 재매칭 시 앵커를 되감지 않고 새 8초 녹음으로 재시도.
- 수동 요청 접수 즉시 상태 표시. 연결/소리 준비 대기 30초, 새 녹음으로 최대 3회 매칭 재시도. 인식 중 버튼 비활성화 제거, 추가 한 건 예약/중복 병합 지원.
- 인식용 복사본에만 DC 제거/최대 8배 음량 정규화. 미터 감도/ADC 게인은 변경하지 않음.
- 표지는 실제 치수와 패딩 stride를 분리하고 aspect-fit 배치. 곡 식별자로 제목/표지 불일치 방지 및 다운로드 실패 재시도/Spotify 대안 추가. 가사 집중 화면에 180px 표지 추가.
- JPEG 실제 색상 자체시험: 초기 R=00f8/G=e007/B=1f00으로 하드웨어 출력과 LVGL의 RGB565 바이트 순서 차이 확인. 변환 추가 후 R=f800/G=07e0/B=001f PASS.
- 실기에서 가사 렌더 후 내부 RAM 부족으로 esp-aes descriptor/TLS 실패 관찰. 폰트 등 일반 malloc의 PSRAM 기준을 512B로 낮추고 TLS 메모리를 SPIRAM으로 이동. 인증서 검증은 유지. 이후 TLS 200 응답 및 내부 여유 약 43KB/최대 블록 31KB 확인.
- 호스트 및 ASan/UBSan 테스트 통과: 인식 재시도 간격/횟수/종료, 가사 끝 시점, PCM DC/정규화, RGB565 바이트 변환.
- IDF 6.0.2 빌드/업로드/해시 검증 통과. 가사 종료 직후 다음 곡 인식 예약 로그 확인. 새 곡 교체/최종 수동 예약 및 표지 사진은 마지막 실기 확인 중.
- 사용자 NVS 가사 지연은 현재 6400ms로 조회됨. 기존 2500ms를 강제로 복구하지 않고 최신 저장값 유지. 감도 -27dBFS 유지.
- 추가 점검: 설정 화면에서 metadata/표지 큐의 곡 ID 갱신이 생략돼 표지가 버려지거나 편집 화면이 재생성될 수 있던 경로 수정. 설정 중에도 안전하게 표지를 보관하며 입력란은 재생성하지 않음.
- USB 연결 도구는 DTR/RTS를 순차 토글하지 않고 HUPCL을 꺼 런타임 설정·모니터링 중 재부팅을 줄이도록 수정. 공개 설정 출력은 관련 로그 구간만 추림.

## 2026-11-26 — 재인식 및 가사 누락 추적

- 숨김 복구 제스처 가드가 재인식 버튼 클릭까지 막을 수 있어 버튼 경로에서 제거. 버튼 접수 로그 추가.
- 공개 USB CONTROL DIAG/RECOGNIZE와 tools/service_control.py 추가. 비밀값을 전달하거나 출력하지 않음.
- 실기 수동 요청: 첫 TLS 연결 실패 후 새 8초 구간으로 재시도, 두 번째 AudD HTTP 200 확인. 내부 RAM 약 106KB.
- 이후 사용자에게 가사가 안 뜨는 현상 확인. 곡 정보 존재만으로 가사 성공으로 판단하지 않음. 실기 LRCLIB 정밀 조회 404, 최종 lyrics=none 확인. 검색 응답/후보와 현재 곡 진단을 추가해 원인 추적 중.
- 진단 펌웨어 재인식: AHOF / Run To You, duration=200000ms. LRCLIB HTTP 200/12064 bytes, lyrics=synced, 아트 400×400 수신 및 상태 lyrics=1/art=1 확인. 화면 표시 여부는 사용자 확인 대기. 이후 주기 인식의 no-match는 기존 가사 데이터를 삭제하지 않음.
- 사용자 최종 확인: 현재 곡이 AHOF의 Run To You가 맞고, 새 펌웨어에서 가사가 실제 화면에 표시됨. 해당 곡의 인식→시간 가사 수신→화면 표시 경로 확인 완료. 앨범 아트의 최종 육안 품질, 다음 곡 자동 전환, 싱크 정확도는 별도 확인 필요.

## 2026-11-26 — 기본 가사 지연 확정

- 사용자가 직접 조정한 +6.4초를 기본값으로 요청. app_settings 초기 lyric_delay_ms=6400 설정. 기존 NVS 사용자 설정과 구조체 버전/자격 증명은 유지.
- 사용자 앨범 아트 품질 양호 확인.
- IDF 6.0.2 빌드/플래시 및 해시 검증 완료. 보드 SETTINGS_OK와 재조회 delay_ms=6400 확인.

## 2026-11-26 — 가로줄과 회전 경로 분석 (설정 변경 없음)

- 사용자 가설: portrait→landscape 전환 문제. 현재 DPI 전송은 native 800×1280 유지, UI만 270도 소프트웨어 회전. h/v를 단순 교환한 구성은 아님.
- IMG_9542 직접 프레임버퍼 정지 패턴에도 미세한 가로줄이 보임. 해당 경로는 LVGL/회전/반복 flush를 우회하므로 순수 회전 버그가 전체 원인이라는 설명은 약함. 사진의 줄 일부는 촬영 모아레 가능성도 있어 육안/촬영 각도 비교 필요.
- 현재 num_fbs=1, avoid_tearing=false이며 custom flush는 스캔 중인 FB에 직접 복사. flush_ready는 복사 완료만 보장하며 패널 VSYNC와 동기화하지 않음. 동적 tearing의 별도 후보. 270도 회전 시 native 행 스캔 경계는 landscape 세로 방향으로 보일 수 있음.
- 80MHz / (880×1312) = 약 69.3Hz 이론 주사율. 60MHz는 약52Hz. 과거 클럭 변경으로 줄 양상이 변한 이력은 패널 타이밍/전송 경로 가능성을 뒷받침하나 원인 확정 아님. 패널 규격 없는 porch 추측 변경은 하지 않음.
- 오른쪽 약80% 세로선은 256 native-row 보정 경계 x≈1024와 위치상 상관. 직접 패턴/보정 전에도 선·감김 이력이 있어 복사 코드 단독 원인으로 단정 불가. 가로줄과 분리해서 검사할 것.
- 권장 분리 시험: 동일 native 정지 패턴을 방향 변환 없이 표시하고 육안 비교 → 80/클럭 한 항목 A/B → VSYNC 동기 이중 FB로 동적 tearing 비교. 기존 정상 앱은 그대로 유지.
- 근거: ESP-IDF v6.0.2 MIPI DSI LCD 공식 문서(고클럭/대역폭 및 패널 timing), Espressif LCD FAQ.

## 2026-11-26 — 가로줄 분리 시험 A 준비

- 사용자 요청으로 회전 없는 정지 패턴부터 순서대로 실기 시험 시작. 현재 음악 앱 바이너리/부트로더/파티션/설정을 채팅 work/line-test-app-recovery에 보관. 제조사 백업 및 NVS는 유지.
- A: BOARD_DISPLAY_RAW_SCAN_TEST=y만 변경. native 800×1280 RGB565 FB에 정지 8색을 직접 한 번 기록하고 캐시 동기화. LVGL 디스플레이/회전 함수/반복 flush 및 터치를 우회. 위치 비교를 위해 기존 scan offset=256 유지. DPI80MHz/DSI1000Mbps/밝기 저장값 유지.
- 이 시험은 화면 갱신을 멈추지만 기존 음악 서비스/오디오 백그라운드는 유지하므로 모든 PSRAM 부하를 제거한 시험은 아님. 결과 수신 전 클럭 변경이나 최종 원인 판정은 하지 않음.
- 시험 A 업로드/해시 검증 완료. 사용자 육안 결과: 정지 패턴에서도 가로줄이 이전과 비슷함. 회전/반복 flush 단독 원인 가능성 낮음. 시험 B는 같은 패턴에서 DPI80→60MHz만 변경.
- 시험 B(60MHz): 사용자 결과 A와 비슷함. IMG_9548에서 native portrait 촬영 시 하단 흰 영역의 굵은 검은 선과 미세한 세로 방향 질감 관찰. 사진 촬영 방향에 따른 줄 방향을 구분할 것.
- 정지 FB에서도 선이 남아 VSYNC/이중 버퍼는 고정선 해결의 우선 시험이 아님. 시험 C: DPI60MHz/DSI1000Mbps 유지, DSI host hardware bars 활성화. BOARD_DISPLAY_HOST_PATTERN 옵션(기본 꺼짐) 추가. FB 픽셀 읽기/회전/CPU 복사를 우회. 기존 offset 보정은 이 경로에 적용되지 않으므로 위치 차이와 선 유무를 분리 판단.
- 시험 C 사용자 결과: 가는 줄/굵은 선 모두 사라짐. IMG_9551에서도 굵은 고정 검은 선 없음 확인. 패널·PHY가 깨끗한 패턴을 표시할 수 있음. 하드웨어 패턴은 DSI bridge 입력을 우회하므로 FB/DMA/bridge 경로 우선 조사. 픽셀 클럭/초기화 전체가 무조건 정상이라는 뜻은 아님.
- 시험 D: RGB888 메모리/DSI/패널 형식을 일치시킨 직접 정지 패턴. DPI60MHz/DSI1000Mbps, offset256 유지. 기본 꺼진 진단 옵션 BOARD_DISPLAY_RAW_RGB888 추가. RGB565 전용 경로와 비교.
- 시험 D 사용자 결과: RGB888에서 가는 줄 사라짐, 굵은 선만 남음. 두 증상의 원인을 분리해서 볼 근거.
- 시험 E: 메모리 입력 RGB565 / DSI bridge 출력 RGB888 / 패널24bit. DPI60/DSI1000 및 offset256 유지. RGB888 출력 옵션은 기본 꺼짐. 출력 형식과 입력 경로를 분리 비교.
- 시험 E 사용자 결과: RGB565 입력→RGB888 출력에서도 가는 줄 없이 굵은 선만 남음. RGB888 출력으로 가는 줄 개선 가능하며 RGB565 UI/FB 유지 가능.
- 시험 F: E와 동일하되 scan offset256→0만 변경. 굵은 선의 패턴 상대/패널 절대 위치를 비교. 원시 패턴의 색상 감김은 예상되는 결과이며 정상 앱용 보정은 최종 복구할 것.
- 시험 F 사용자 결과: offset0에서도 굵은 선은 패널의 같은 위치. 소프트웨어 순환 복사 경계가 선을 만드는 설명은 약함.
- 시험 G: HFP40→48만 변경. 60MHz DPI, DSI1000Mbps에서 880픽셀 줄은 1833.333 byte clocks로 반올림됨. 888픽셀 줄은1850 clocks로 정확해 host/bridge line-period 양자화 후보를 분리. 새 Kconfig 기본40 유지, trial48은 패널 검증값으로 확정하지 않음. offset0/출력888/입력565 유지.
- 시험 G 사용자 결과: HFP48에서도 이전과 비슷함. 타이밍 정수화 가설 지지되지 않음. 최종 복구 때 HFP40으로 되돌릴 예정.
- 시험 H: G 상태에서 DSI lane1000→1500Mbps만 변경, 제조사 예제 사용값. RGB565입력/RGB888출력/60MHz/HFP48/offset0 유지. 굵은 선의 전송 조건 민감도를 비교.
- 시험 H 사용자 결과: lane1500에서도 비슷함. 전송 속도 증가는 효과 없음.
- 음악 앱 복구: RAW/HOST/RAW888 끔, 입력565→출력888 켬, DPI60MHz/DSI1000Mbps, offset256/HFP40 복구. 80MHz×24bit 출력은 lane1000 2개에 비해 여유가 작으므로, 사용자 검증된 60MHz 출력888 조건 유지.
- 가는 줄 개선은 확인됨. 굵은 선은 정지 FB에서도 유지되고 host 패턴에서는 없어 FB→bridge/프레임 경계 경로 조사 여지. 이중 FB/VSYNC는 정지 화면 고정선에 직접 근거가 약해 이번 단계에서 임의 도입하지 않음. 최종 UI 육안 확인 필요.

## 2026-11-26 — 사용자 요청 웹 유사 사례 조사

- ESPHome 공식 문서: JC8012P4A1 batch2624 이후 V2 패널 선택 필요, 잘못된 드라이버는 horizontal lines 유발한다고 명시. https://esphome.io/components/display/mipi_dsi/
- HomeTiles issue18(당사자 실기): V2 표204명령 및80MHz/VSW4/VBP10/VFP30, 구형은60MHz/4/8/20. https://github.com/GalusPeres/HomeTiles/issues/18
- 공개 issue 본문 표와 로컬 factory 표를 파싱 비교: 204명령 모두 cmd/data/length/delay 동일. 현재 초기화는 V2표이나 세로 porch는 old8/20. 타이밍 불일치 후보 발견. 단, 이 불일치가 고정선의 원인이라고 확정하지 않음.
- esp-iot-solution issue762: 다른720×720패널/rev1.3에서 고정열 왜곡, hostpattern정상, triplebuffer도증상유지. 현재와 부분 유사하나 동일원인 근거없음. https://github.com/espressif/esp-iot-solution/issues/762
- esp-idf19188의 v3.2/hostpattern정상 사례는 최종적으로 DPI clock 보상 수정과 관련. 현재60/80은240MHz 정수분주라 그대로 적용할 근거 약함. https://github.com/espressif/esp-idf/issues/19188
- 음악 앱 RGB888출력/60MHz/DSI1000/offset256/HFP40 복구 업로드 및 해시 검증 완료. 다음 후보는 V2 vertical porch10/30 비교.

## 2026-11-26 — V2 세로 여백 비교 시험 I

- 사용자 요청: 신형 VBP10/VFP30 시험. 기존8/20 복구용 앱/설정을 work/recovery-app-rgb888-v8-20에 보관.
- 세로 porch만10/30으로 변경. VSW4, H20/20/40, DPI60MHz, DSI1000Mbps, RGB565 FB→RGB888 출력, offset256 및 일반 음악 UI 유지. NVS+6400ms/감도-27 유지.
- VBP/VFP를 Kconfig로 분리하고 기본8/20은 유지. trial10/30의 출처는 HomeTiles issue18 V2 패널 실기 보고. 부팅 로그에 실제 타이밍 추가. 결과 확인 전 고정선 해결로 선언하지 않음.
- 시험 I IDF6.0.2 빌드/플래시 및 해시 검증 완료. 사용자 화면 결과 대기.
- 시험 I 사용자 결과: 화면이 밀림(IMG_9552). 동일204명령표라는 사실만으로 V2 porch10/30이 현재 패널/60MHz 조합에 적합하다고 볼 수 없음. 임의 offset 재보정으로 덮지 않고 VBP8/VFP20 복구. RGB888 출력으로 가는 줄을 개선한 기존 조건 유지. 굵은 선 해결 미확인.
- VBP8/VFP20 복구 빌드/플래시 및 해시 검증 완료. 사용자 확인: 화면이 원래 위치로 돌아옴. 최종 유지 조건은 RGB565 입력→RGB888 출력, DPI60MHz/DSI1000Mbps, H20/20/40·V4/8/20, offset256. 굵은 고정선은 미해결.

## 2026-11-26 — 굵은 선 FIFO 원인 진단 J

- 사용자 추가 원인 분석/해결 요청. IDF v6.0.2의 bridge underrun reporting에서 fifo_underrun_discard_vcnt=h_size(800) 설정 확인. 레지스터 설명상 초기 line-count 영역의 underrun interrupt가 가려질 수 있으므로 기존 무오류 로그만으로 FIFO 부족을 배제하지 않음.
- 진단 J: 기존 RGB565→RGB888/60MHz/DSI1000/8·20/offset256 유지한 raw 정지 패턴. bridge fallback30bit를 all-one(white)로 설정하고 early-line mask0. 기존 레지스터 정의에 근거하며 기본 꺼진 Kconfig 진단 옵션으로만 적용. FB 예상 밖 검은 픽셀 수도 확인.
- 선 색상 변화와 underrun 로그 여부로 output starvation 가설을 검사. 새로운 패널 전압/미확인 vendor register는 변경하지 않음. 진단 후 일반 앱 복구 필수.
- 진단 J 사용자 결과: 흰 fallback에서도 검은 선 그대로. 20초 unmasked 구간 underrun 로그0. FIFO 부족이 선이라는 가설 지지되지 않음.
- 시험 K: 공개 V2 정상 프로파일을 함께 적용(80MHz/1500Mbps/V4·10·30/H20·20·40), 보정offset0 및 RGB565입력→RGB888출력 정지 패턴. 일부 porch만 바꾼 I와 구분해 coherent profile을 시험. FIFO 진단 해제. 위치와 선 유무를 별도 확인할 것.
- 진단 J 재부팅 로그: 예상 밖 검은 FB 픽셀0, white fallback 설정 확인. 선 유지와 함께 단순 FB 검은 데이터/underrun 가설을 지지하지 않음.
- 시험 K 사용자 확인: 굵은 선 사라짐. offset0에서 흰 표식 왼쪽 위와 빨강→회색 순서 모두 정상. V2 전체 프로파일80MHz/1500Mbps/V4·10·30/H20·20·40 및 출력888로 선과 원점 감김 함께 개선. 특정 단일 값이 유일 원인이라고 단정하지 않음.
- 정상 앱 적용: RAW/FIFO/HOST/RAW888 끔, offset0. 더 이상256줄 소프트웨어 보정 및 custom CPU flush 우회가 필요하지 않음. SDK defaults/Kconfig에 검증된 조합 반영. clean raw 바이너리/설정은 work/recovery-clean-native-v2에 보관. 일반 UI·터치 최종 확인 대기.
- 정상 앱 빌드/플래시/해시 검증 완료. 실기 로그80MHz·1500Mbps·H20/20/40·V4/10/30, Display1280×800 touch ok, 약45~50fps. 25초 수집 중 underrun/cache/scan/crash 오류 없음. JPEG color self-test PASS. 화면·터치 사용자 최종 확인 대기.
- 사용자 최종 실기 확인: 일반 음악 화면에서 선·화면 위치·터치 모두 정상. 굵은 선 수정 완료. 검증된 V2 전체 조합을 SDK defaults/Kconfig에 반영했고 offset256 임시 보정 제거. 단일 porch/clock 값 각각의 필요충분성까지 증명한 것은 아니며, 전체 조합으로 정상화됨을 기록.

## 2026-11-26 — 앨범 아트 기본 LP 애니메이션

- 사용자 요청: 음악이 없을 때 전체 화면 앨범 아트에 회전 LP 표시. vinyl.c/.h 추가, 기본 음악 텍스트 타일을 LP로 교체. 전체/곡 정보/가사 집중의 표지 영역에 일관 적용.
- 검은 원판/홈/따뜻한 중앙 라벨을 PSRAM RGB565 canvas에 캐시. 반사광 두 개와 중앙 마크만20Hz로 갱신,8초1회전. 큰 회전 이미지/매 프레임 할당 없음. 부모 삭제 시 픽셀과 상태 해제.
- 표지 미수신 시 LP, 실제 표지 도착 시 기존 aspect-fit 이미지. 연속10초 RMS<-55dBFS면 기존 표지를 보관한 채 LP 전환, 다시 소리가 들리면 저장 표지 복구. 무조작 숨김에서도 아트 영역은 유지. 설정/곡 전환 시 위젯 수명 처리.
- IDF6.0.2 빌드 통과, 보드 업로드와 실기 성능/표시 확인 진행 중. 가사 지연6400ms 및 검증된 패널 설정 유지.
- 업로드/해시 검증 완료. 실기 부팅 LP 생성 로그와 검증된 패널 타이밍 확인. 22초 수집 중 crash/underrun/assert 오류 없음, UI 업데이트 약47~49Hz, LP에 맞춘 화면 갱신 약17~20Hz. 실제 회전/자동 표지 전환은 사용자 확인 대기.
- 사용자 실기 확인: LP가 정상적으로 돌아감. 기본 표지 애니메이션 표시/회전 확인 완료.

## 2026-11-26 — LP에서 실제 표지로 복귀 보강

- 사용자: 곡 인식됐는데 LP 유지. 현장 DIAG: Landing in Love/HANRORO, lyrics1/art0, stage5 확인. 이후 idle에서도art0 유지. 메타데이터/가사 성공과 표지 수신을 구분함.
- UI: 성공 인식 timestamp(recognized_us) 및 새 표지 수신 시 이전 quiet 판정/대기 시간을 초기화. 표지 수신 즉시 LP 교체 로그 추가. NVS 구조체와 설정은 변경하지 않음.
- 서비스: 표지 URL을 워커가 유지하고 다운로드 실패 시5초 간격,총3회 자동 재시도. 추가 AudD 인식 요청 없음. track ID 달라지면 과거 표지 재시도 폐기. 주/대체 URL 존재 여부 로그로 표지 미제공과 통신 실패를 분리.
- IDF6.0.2 빌드 통과, 보드 적용 및 실제 표지 복귀 확인 진행 중.
- LP 복귀 수정 실기: HANRORO 0+0, lyrics1/art1 확인. 사용자 실제 앨범 아트 전환 확인 완료.

## 2026-11-26 — 프리텐다드 교체

- 사용자 요청으로 UI 폰트를 Pretendard Regular(v1.3.9 공식 static alternative TTF 원본)로 교체.2,725,828bytes, cmap14,336개, 한글 완성형11,172자 전체 포함 검사. 수정/부분집합 없이 배포 ZIP과 바이트 동일 확인.
- 글자 표시14/24/32/48px, 아날로그 눈금/VU·디지털 수치 및 UI 상속 폰트까지 통일. LVGL 아이콘 등 없는 글리프만 Montserrat 보조.
- 원본SIL OFL은 assets/fonts/OFL-Pretendard.txt에 보관, THIRD_PARTY와 설치/검증 tools/build_font.py 갱신. 기존 Noto파일/라이선스는 채팅work/pre-pretendard-font에 보관.
- Pillow 한글/영문/숫자4크기 시각 검사 완료. IDF6.0.2 빌드 통과, 앱0x452eb0/0x600000(28%여유). 실기 업로드/폰트초기화 확인 진행 중.
- 업로드/해시 검증 완료. 실기 Pretendard Regular14/24/32/48px·2725828bytes 초기화 정상, UI 업데이트 약46~50Hz, 수집 구간 panic/underrun/assert 오류 없음. 기존 패널80MHz/1500Mbps/V4·10·30 및 LP 정상 생성 유지.

## 2026-11-26 — GitHub 첫 업로드 준비

- 사용자 요청으로 연결된 GitHub 앱의 fbrown35/uv-lyric-meter(빈 공개 저장소) 확인. 로컬main/origin 초기화.
- 최신 표시 설정/프리텐다드/LP와 표지 복귀를 README·사용법에 반영. 비어 있는 .secrets.example.json 제공.
- 실제 자격 증명 값/인증 키 패턴 검사0건. secrets/build/managed_components/flash backup/test 실행파일 제외. SDK defaults와 dependency lock, OFL 및 외부 컴포넌트 라이선스 포함. 호스트 테스트 통과.

## 2026-11-26 — 간헐적 파란 화면/자동 재부팅 안정성 수정

- 사용자: 파란 화면 뒤 자동 재부팅/Wi-Fi 재연결. 수정 전45초 수집에서 reboot/panic 자체는 미재현. JPEG decoder rxlink ESP_ERR_NO_MEM 반복은 실제 관찰. 단순 Wi-Fi 설정 문제로 판단하지 않음.
- JPEG 디코더 엔진/내부 DMA descriptor를 UI/네트워크 전 초기 확보해 워커가 재사용. 작은 default malloc도 PSRAM 우선(alwaysinternal0), 내부 DMA reserve64KB. 큰 그림/PCM/폰트는 기존처럼PSRAM.
- LCD_DSI_ISR_CACHE_SAFE/DW_GDMA_ISR_IRAM_SAFE 활성화. LVGL9 포트는 내부 RAM context와 semaphore만 ISR에서 접근하며 task flush-wait에서 완료 처리. PSRAM LVGL객체에 ISR 직접 접근 제거. callback 등록 오류 처리 추가.
- ELF 검사: DSI safe callback, DMA rearm 관련함수, xQueueGiveFromISR 모두0x4ff... IRAM에 배치 확인. 호스트 테스트/IDF6.0.2 빌드 통과.
- BOOT reset_reason,30초 HEALTH heap/DMA통계, DIAG reset_reason/메모리 추가. FLASH_TEST는 별도diag namespace에서12회1KB NVS쓰기/commit 후키삭제, 사용자설정/비밀값은 변경하지 않음. 실제캐시중단회귀시험용.
- 이전80MHz/1500Mbps/V4·10·30/offset0/RGB888 패널 보정은 유지. 재부팅 직접원인은 아직stacktrace로확정하지 않았으며 업로드 후스트레스/연속동작 검증 예정.
- 업로드/해시 검증 완료. 별도diag namespace NVS1024byte×12회×3세트(총36회) 모두ESP_OK. 사용자 현재 화면정상 확인.
- 130초연속 로그: 가사/아트2곡, HTTP200, JPEG400×400 성공. 의도적USB reset 이외 재부팅/패닉/underrun/메모리할당실패없음. 내부 free169855B, DMAfree130775B/최대63488B, 내부최소169219B로안정. UI 업데이트 약40~50Hz, 정지화면 render감소는 invalidation없는 정상상태.
- IRQ함수와 DMA재시작함수 ELF IRAM 배치확인, UART공개설정지연6400/감도-27 유지확인예정. 진단 age의 worker timestamp 동시갱신 unsigned underflow도 시각샘플순서로수정. 장시간 간헐재부팅원인은 기존panic미확보이므로 완전확정으로표현하지 않음.
- 진단 timestamp 수정 포함 최종 앱 업로드/해시 검증 완료. git diff --check 통과. 기존 설정과 연결 상태 재조회 완료(최종 로그는 채팅work에보관).

## 2026-12-01 — 리셋 원인 확보 장치 + 10분 무음 잠자기/캘린더 화면 (업로드 전)

- 리셋 원인: 기존 펌웨어는 코어덤프 꺼짐(ESP_COREDUMP_ENABLE_TO_NONE)이라 시리얼 미연결 상태의 리셋 원인이 남지 않았음. 현장 DIAG(업타임18초)는 reset_reason=1(전원 켜짐, 사용자가 USB 재연결)이라 직전 파란 화면 리셋 원인은 **미확보**. 추측으로 확정하지 않음.
- 추가: partitions.csv에 coredump 0xF10000/256K(기존 storage 뒤 빈 영역, 다른 파티션 오프셋 불변), sdkconfig ESP_COREDUMP_ENABLE_TO_FLASH(ELF). app_settings/boot_report.c: diag namespace "boots"에 최근8회 reset reason/부팅 횟수 기록, 부팅·CONTROL DIAG에서 BOOT_HISTORY와 저장된 CRASH(task/pc/mcause/mtval/ra/panic reason) 출력. service_control.py가 두 줄을 함께 표시.
- 연결 관찰(20:01~20:06): Mac 로그상 USB 장치 분리 사유는 모두 "hardware connection lost", 이후 cableChange on/off 반복하며 미열거. 사용자 확인으로 보드 화면은 계속 정상이었음 → 펌웨어 리셋이 아니라 케이블/커넥터 접촉 문제로 판단. Chrome/zoom/ego lite가 USB 장치 열기를 시도하는 로그도 있음(실패, 영향 미확인).
- 잠자기 화면: RMS<-55dBFS가 CONFIG_MUSIC_DISPLAY_SLEEP_AFTER_S(기본600초) 이어지면 시계(120px Pretendard, 지연 생성)/날짜/오늘 일정 화면, 백라이트 최대30%. 소리 복귀 시 즉시 원래 화면·밝기 복귀, 터치 시 10분간 깨움(깨우는 터치는 버튼 실행 안 함). 잠자기 중 미터/가사/아트 갱신 생략.
- 캘린더: 사용자 선택으로 비공개 iCal URL 방식. NVS music/ical_url에 별도 저장(config_v1 구조체 불변), USB `CALENDAR {...}` 명령과 tools/provision_calendar.py(.secrets.json의 google_ical_url, --clear 지원). URL은 로그/코드/sdkconfig에 남기지 않음. provision.py는 이제 세 자격 증명 키만 전송.
- components/calendar: ical_day.c 순수 C 스트리밍 파서(512B 줄 버퍼, 오늘 겹치는 일정 최대16개, folding/escape/UTF-8 잘림 처리, TZID·floating=기기 로컬, Z=UTC, DATE=종일, DURATION, STATUS:CANCELLED, RRULE DAILY/WEEKLY(BYDAY)/MONTHLY(BYMONTHDAY, nBYDAY)/YEARLY + INTERVAL/UNTIL/COUNT, EXDATE, RECURRENCE-ID 변경 회차). 그 외 RRULE(BYSETPOS 등)과 TZID별 시간대 변환/DST는 미지원. calendar_service.c는 잠자기 진입 시와 15분마다만 TLS 요청(인식 중 내부RAM 경합 회피), 실패 시 30초 후1회 재시도, 이전 목록 유지. TZ는 CONFIG_MUSIC_DISPLAY_TIMEZONE(기본 KST-9).
- 검증: 호스트 테스트(+ical 케이스 11종, 7바이트 분할 스트리밍) 및 ASan/UBSan 통과. IDF6.0.2 빌드 통과, 앱 0x45bd60/0x600000(27% 여유), 신규 경고 없음.
- 미완: 보드 업로드/실기 로그 미실시(USB 연결 불안정). .secrets.json에 google_ical_url이 아직 비어 있음. 다음: 안정된 케이블로 업로드(파티션 테이블 포함 전체 flash) → provision_calendar.py → 11분 무음 시험과 사진 확인 → 장시간 연결 상태로 BOOT_HISTORY/CRASH 수집.
- 업로드(2026-12-01 저녁): 첫 idf.py flash는 앱 43%에서 USB "hardware connection lost"로 중단(부트로더/파티션 표는 검증 완료). 케이블 교체 후 앱을 256KB×18조각 재시도 방식으로 기록, 이후 bootloader/partition/app 전체 verify-flash digest 일치.
- 실기 부팅 30초: coredump 파티션 인식(Init core dump to flash, 0xf10000 256KB), BOOT_HISTORY boots=1 recent=11(의도적 USB reset), CRASH none stored. render 약41~46fps, panic/underrun/NO_MEM 0건. NVS 설정 유지(delay 6400, automatic=1; vu_ref는 기존 NVS값 -30 그대로, 변경하지 않음).
- 남은 일: google_ical_url 입력 후 provision_calendar.py, 11분 무음 잠자기 화면 실기/사진 확인, 다음 파란 화면 리셋 뒤 DIAG로 CRASH/BOOT_HISTORY 수집.
- 무음 판정 보정: 실기 1차(13분) 중앙값 -65dBFS였지만 짧은 생활 소음(200ms 샘플 85개가 -55 이상)이 10분 타이머를 계속 리셋, 최장 무음247초로 미진입. 2차(“2초 연속 소리” 규칙)도 UI 16ms 샘플의 산발 스파이크가 이어져 미진입. 최종: level_meter/silence_timer.c(순수 C, 호스트/ASan/UBSan 테스트) — loud 표본의 1초 EMA가 0.6 이상일 때만 음악으로 판단. LP 10초 판정은 기존 그대로. render 로그에 silent 초 표시.
- 실기 3차: silent 카운터가 끊김 없이 증가, 부팅 603.9초에 SLEEP enter. 사용자 사진: 어두운 화면, 21:52 큰 시계, “12월 1일 화요일”, “오늘 일정 / 캘린더가 설정되지 않았어요” 정상. 음악 재생 시 688.2초 SLEEP exit(직전 mic 약 -51dBFS), silent 0s. 전 구간 panic/NO_MEM 없음, CRASH none stored. 로그 수신용 포트 열기는 USB reset(reason 11)을 일으키므로 시험 중 재접속 주의.
- 남은 일: google_ical_url 입력 → provision_calendar.py → 일정 표시 실기 확인. 다음 파란 화면 리셋 뒤 DIAG로 CRASH/BOOT_HISTORY 수집.

## 2026-12-01 — 파란 화면 리셋 원인 확보 및 수정

- 사용자 신고 직후 DIAG(리셋 없음): reset_reason=4(PANIC), BOOT_HISTORY recent=4,11…, CRASH task=taskLVGL, reason "assert failed: tlsf_free tlsf.c:630 block already marked as free"(힙 이중 해제).
- 코어덤프(0xf10000) 읽어 ELF 스택 스캔+addr2line(espcoredump/gdb17은 이 코어에서 내부 오류): frame → update_text(music_ui.c:633) → lv_label set_text → lv_text_get_next_line → ttf_get_glyph_pair_kerning_width → lv_cache_acquire_or_create(kerning cache) → cache_evict_one → tiny_ttf_kerning_cache_free_cb → tlsf_free assert.
- 원인(LVGL 9.4.0 managed component): tiny_ttf_kerning_cache_compare_cb가 glyph index 차이를 int8_t(lv_cache_compare_res_t)로 반환. 한글 glyph index(수천 단위) 차이가 잘려 부호/0이 틀어짐 → LRU 레드블랙트리 불변식 깨짐 → 제거/축출 시 같은 노드 이중 해제. 같은 함수는 kerning entry를 glyph_cache로 release하는 실수도 있음. glyph/draw-data 비교 함수는 정상(>/< 비교).
- 수정: CONFIG_LV_TINY_TTF_CACHE_KERNING_CNT=0(sdkconfig.idf6, sdkconfig.defaults에 이유 주석). LVGL 자체의 "No cache" 경로로 kerning 직접 계산, 깨진 트리/잘못된 release 경로를 타지 않음. managed_components 패치 없음. 실기 렌더 약40~46fps로 이전과 동일.
- CONTROL CRASH_CLEAR(esp_core_dump_image_erase) 추가, 수집한 코어는 build-idf6/crash/core-2026-12-01-tlsf.bin(빌드 폴더, Git 제외). 수정 앱 업로드/해시 검증, CRASH_CLEAR ESP_OK 후 CRASH none stored 확인. 장시간 재발 여부는 soak 진행 중.
- 수정 후 15분 soak(한국어 곡 6곡 인식): 시작 USB reset 1회 외 재부팅/패닉/tlsf 0건, render 중앙값45fps. 장시간(수 시간) 재발 여부는 계속 관찰.

## 2026-12-01 — 한국어 곡이 영어 제목으로 인식될 때 가사 누락 개선

- 원인: LRCLIB get 404 후 search 결과를 AudD 제목·가수와 대소문자만 무시한 **정확 일치**로만 채택. "Unspecial / 태연 (TAEYEON)"처럼 표기가 다르거나 한글 제목이면 버림. soak 중 6곡 중 3곡은 q="가수 제목" 검색 결과 자체가 0건.
- lyrics/lyric_match.c(순수 C, 호스트/ASan/UBSan 테스트): 정규화(영문 소문자·숫자·비ASCII만 유지, UTF-8 경계 보존) 후 포함 관계로 이름 비교. 채택 규칙: 제목+가수 일치 ±3초(길이 모르면 길이 무시), 제목만 일치 ±2초, 가수만 일치 ±1초(가수 검색에서만). 시간 가사 우선.
- music_service: AudD apple_music(name/artistName)와 spotify(name/artists[0].name) 표기를 함께 기록(Recognized 로그). 검색 순서: get → q=가수+제목 → 대체 표기 1회 → track_name=제목 → (길이 아는 경우) q=가수(대체 표기 우선). 시간 가사 찾으면 중단, 최대 4회 검색. 실기 결과 확인 진행 중.
- 실기(22:20~22:28, 한국어 곡 3곡): Redoor "Forever Has Always Been" get 200, AKMU "Joy, Sorrow, A Beautiful Heart" get 200, OVAN "Flower" get 404 → q=가수+제목 검색 191KB에서 "Flower / 오반(OVAN)" 등 후보 채택, 3곡 모두 시간 가사. 재부팅/패닉 0건. 이 3곡은 AudD/Apple/Spotify 표기가 모두 영어로 동일했으므로, 실제 한글 제목만 있는 LRCLIB 항목에 대한 title-only/가수+길이 경로는 아직 실기에서 발동하지 않음(호스트 테스트만).

## 2026-12-01 — 캘린더 URL 등록

- 사용자가 .secrets.json에 google_ical_url 입력(형식만 검사: https/calendar.google.com/.ics/공백 없음, 값 미출력, 권한 0600 유지). tools/provision_calendar.py로 NVS 저장 CALENDAR_OK.
- CONTROL CALENDAR_REFRESH 추가(calendar_service_refresh; 로그는 상태와 개수만, URL/일정 제목 미출력). service_control.py가 CALENDAR fetch 줄까지 대기.
- 실기: CALENDAR fetch err=ESP_OK http=200(chunked) today=0. Mac에서 같은 피드를 같은 ical_day.c로 개수만 검증: 16 VEVENT, RRULE 0, 마지막 일정 2026-11-04, 12/1~12/3 일정 0건(실제와 일치). 11/1~11/4는 원본 DTSTART 각1건 = 파서 각1건. 따라서 오늘 화면의 “오늘 남은 일정이 없어요”는 정상. 실제 일정 행 표시 화면은 오늘 일정이 생기면 사진 확인 필요.

## 2026-12-14 — Shazam(RapidAPI apidojo) 무료 인식 추가, AudD는 대체용 (업로드 전)

- 순서: RapidAPI 키가 NVS에 있으면 Shazam `POST https://shazam.p.rapidapi.com/songs/v2/detect?timezone=Asia%2FSeoul&locale=ko-KR`
  (헤더 X-RapidAPI-Key/X-RapidAPI-Host/Content-Type: text/plain, 본문 = 44.1kHz 모노 s16le 원시 PCM 5초(441000B)의 base64).
  HTTP 429/403/401 또는 월 한도(로컬 480회) 도달 시 Shazam을 1시간 쉬고, **AudD 토큰이 있을 때만** 같은 녹음으로 AudD 호출. 없으면 한국어 상태 문구.
  일치 없음/5xx/연결 실패는 AudD로 넘기지 않음(유료 요청 절약). TLS 인증서 번들 검증 유지.
- 응답 매핑: track.title→제목, subtitle→가수, sections[].metadata[] 중 Album/앨범→앨범, Released/발매일→발매, images.coverart(주)/coverarthq(대체)→표지,
  matches[0].offset(초)→AudD timecode와 같은 위치(업로드한 5초 구간의 시작 시각 기준). matches 비어 있음=곡 없음. Shazam은 곡 길이/Apple·Spotify 대체 표기가 없음.
- 새 파일: components/recognizer/pcm_resample.c(147/160 다상 windowed-sinc, 512샘플마다 yield), shazam_parse.c(cJSON 방어적 추출),
  components/music_service/Kconfig(Shazam 간격/재시도/월 한도/정지 시간), test_recognizer_extra/(별도 Makefile, ASan/UBSan).
- 변경: music_service.c(request를 shazam_request/audd_request/apply_match로 분리, LRCLIB get에서 빈 album_name 생략, DIAG에 SERVICE_RECOG 줄),
  app_settings(NVS music/rapidapi_key 별도 저장 — config_v1 구조 불변, PROVISION에 선택 필드 rapidapi_key, quota 네임스페이스 월별 카운터),
  tools/provision.py(rapidapi_key 지원, audd_token 빈 값 허용), tools/service_control.py, .secrets.example.json, .gitignore.
- 요청 절약(키가 있을 때만): 주기 재확인 = max(사용자 interval_s, 600초). 가사 종료 후 다음 곡 재시도 8/15초 → 30초, 최대 4회 뒤 주기 재확인으로 넘어감.
  무음 중 요청 생략은 기존대로. 수동 버튼과 가사 종료 즉시 인식은 그대로. AudD만 쓰는 경우 동작은 기존과 같음.
- 확인: `make -C test_recognizer_extra` 653 checks 통과(1kHz 최대오차 4.8LSB, 23kHz 앨리어싱 -46.6dB, 잘린 JSON 전 구간 ASan 무사).
  `idf.py -B build-shazam -D SDKCONFIG=sdkconfig.shazam build` 성공, 수정 파일 경고 0, 앱 0x4610d0(27% 여유).
- 미확인: 실제 키가 없어 Shazam 실호출/응답 형식(특히 ko-KR 로케일의 metadata 제목 문구), offset 기준점과 가사 싱크(+6400ms는 AudD 기준으로 맞춘 값),
  429/403 실제 반환 여부, 보드 업로드/실기 모두 미검증. 설정 화면(ui)은 아직 AudD 토큰만 편집하며 RapidAPI 키는 provision.py로만 넣을 수 있음.

## 2026-12-14 — 사진 스타일 미터·LED 스펙트럼·카세트 (업로드 전)

사용자 요청: 참고 사진(상용 스트리머의 VU/스펙트럼 화면)과 거의 같은 모습, 피크 낙하 애니메이션, 카세트 애니메이션.
저장소는 사용자가 비공개로 전환 예정. 로고·상표 글자는 넣지 않음.

**바뀐 파일**
- `level_meter/spectrum.c`(순수 C): 2048점 FFT(Hann, 48kHz), 20개 로그 대역(50Hz~20kHz, 사진의 눈금과 같은 값),
  풀스케일 사인 = 0dB 기준. `peak_fall_t`: 빠른 상승, 선형 하강, 피크 캡 홀드 후 **중력 가속 낙하**.
- `audio_in`: 10ms 블록 2개마다(약 50Hz) 스펙트럼 계산, `audio_in_status_t.spectrum_db[20]`. 작업 버퍼 약 40KB는 PSRAM.
- `ui/spectrum_meter.c`: 디지털 스타일을 L/R 막대 2줄에서 LED 스펙트럼으로 교체. 테마 4종(모노, 레인보우,
  그리드+좌우 세로 L/R 캡슐, 퍼플+청록 피크). 정적 배경과 '모두 켜진' 비트맵을 캐시하고 막대마다 잘라 보여 줘서 바뀐 줄만 다시 그림.
  아래 L/R 가로 막대(마이크가 하나라 같은 값).
- `ui/analog_meter.c`: 스킨 11종(앰버, 블랙 아크, 크림 패널, 블루 돔, 시안, 라운드, 그린 니들, 피치, 라이트, 그린 아크(모노 1개), 오렌지).
  방사형 그라데이션을 위해 `CONFIG_LV_USE_DRAW_SW_COMPLEX_GRADIENTS=y`(정적 캔버스에서만 사용).
- `ui/cassette.c`: 카세트 스타일(블랙/클리어). 테이프 팩 반지름이 곡 진행률(position/duration)에 따라 왼쪽→오른쪽으로 이동,
  릴 회전 속도 = 테이프 속도/팩 반지름, 소리가 있을 때만 회전. 길이를 모르면 4분에 걸쳐 천천히 이동. 라벨에 제목·가수.
- `ui/music_ui.c`: 스타일 3종(아날로그/디지털/카세트) 순환(버튼, 두 번 탭), 테마는 버튼·세로 밀기로 순환.
  `digital_meter.c` 삭제.
- `app_settings valid()`: style<3, digital_theme<4, analog_theme = 아날로그 스킨(bit0-7, <11) | 카세트 스킨(bit8-15, <2).
  `config_v1` 블롭 크기·구조는 그대로(Wi-Fi/토큰 설정 유지).
- Shazam(RapidAPI) 인식: 별도 섹션 참고.

**확인한 내용**
- 호스트 테스트 통과: 620Hz/4.1kHz 사인이 해당 대역에서 0/−20dB ±0.6dB, 먼 대역 −40dB 미만, 무음은 바닥값,
  피크 캡 홀드 0.45초 뒤 낙하 거리가 구간마다 늘어남(가속), NaN/음수 dt 무시.
- IDF 6.0.2 빌드 통과, 새 경고 없음, 앱 0x463080(27% 여유).

**남은 문제**
- 보드 미연결로 업로드/실기 미확인. 화면 사진으로 스킨별 모양, 스펙트럼 높이 보정(현재 대역 창 vu_ref−42 ~ vu_ref+3dB), fps 확인 필요.
- 이전 NVS의 analog_theme 0~4는 새 스킨 0~4로 그대로 읽힘(이름은 바뀜). digital_theme 0~2도 그대로 유효.

## 2026-12-14 — 실기 피드백 반영 (업로드 완료)

- 사진 피드백: 피치 스킨의 큰 "dB"가 피벗 덮개와 겹침, "+3" 잘림 → 덮개 스킨은 큰 dB 생략, 눈금+글자가 폭 안에 들어오도록 반지름 자동 축소.
- 블루 돔이 알약 모양 → 위쪽 반원 + 평평한 아래(잘라낸 하반부, 어두운 받침과 파란 가장자리 빛), 양끝 −/+, 아래 가운데 흰 dB.
- 피치/라이트를 참고 사진처럼 **일자 눈금 막대**로 교체: 굵은 검은 막대, 오른쪽 과부하(빨강/흰색), 바늘 방향으로 기운 눈금,
  막대 아래 흰 dB, 아래 줄무늬, 하단 **검은 반원 + 실버 허브**(CAP_BLACK). 바늘은 막대 위 60px까지 길게.
- 입체감: 모든 스킨에 바늘 그림자(오른쪽 아래 4/6px, 반투명), 눈금 호/막대/틱 그림자, 테두리 위·왼쪽 하이라이트, 유리 안쪽 상단 그림자.
- 카세트 재작성: 숯색 본체+몰딩 선, 나사 5개, 라벨(위 "PCM 48kHz", 아래 "제목 · 가수", 오른쪽 절반 앨범 대표색 그라데이션),
  흰 림+바큇살 6개+가운데 구멍 릴, 눈금 있는 창, 사다리꼴 하단(구멍 4개), 아래 모서리 동심원, 양옆 호박색 L/R LED 열.
- **크래시 수정**: 새 그림 코드에서 taskLVGL 스택 오버플로(Stack protection fault, lv_obj_get_style_prop) → LVGL 태스크 스택 8KB→20KB.
- **성능 수정**: 막대/캡/LED를 각각 객체로 두면 한 프레임에 무효 영역이 32개를 넘어 LVGL이 화면 전체를 다시 그림(스펙트럼 약 9fps).
  스펙트럼·카세트 LED를 하나의 그리기 객체로 바꾸고 막대마다 한 영역만 무효화 → 스펙트럼 25~45fps, 카세트 17~30fps(조용한 방).
- tools: `serial_link.py`가 /dev/cu.usbmodem* 자동 선택(UV_PORT로 지정 가능), `set_option.py`에 style 0~2/테마 옵션,
  `theme_sweep.py`로 전체 스킨 순회(오류·fps). 17종×화면2종 오류 0.
- 남은 일: 스킨별 사진 확인, 카세트 회전 시 fps(17) 개선 여지, WiiM 연동(아래 조사).

## 2026-12-14 — WiiM Ultra 연동 (업로드·실기 확인)

- mDNS(_linkplay._tcp)로 WiiM Ultra 발견: `WiiM-Ultra.local` = 10.0.1.5(DHCP 예약 권장). HTTP 80 닫힘, HTTPS 443만 열림.
  최신 펌웨어는 **LinkPlay 공용 클라이언트 인증서(mTLS)**가 없으면 빈 응답. python-linkplay 공개 인증서로 getPlayerStatus/getMetaInfo 응답 확인.
- `recognizer/wiim_parse.c`(순수 C, 호스트/ASan 테스트): getPlayerStatus(상태, curpos/totlen ms, Title/Artist/Album 16진수 UTF-8),
  getMetaInfo(제목·가수·앨범·albumArtURI·샘플레이트), "unknow/un_known/Unknown" → 빈 값, 키 뒤 공백 허용, UTF-8 경계 자르기.
- `music_service.c`: 1초마다 getPlayerStatus. 재생/일시정지 + 곡 정보가 있으면 WiiM이 곡을 공급(마이크 인식 중지).
  곡이 바뀌면 getMetaInfo → apply_match(exact): LRCLIB 가사(정확한 곡 길이), 표지는 WiiM 주소(https) 또는 iTunes 검색 API(무료).
  같은 곡이면 400ms 이상 어긋나거나 일시정지일 때 위치 재동기화. 위치는 왕복 시간의 절반으로 보정.
  WiiM 곡은 lyric_delay_ms(+6400, 마이크 인식용) 대신 `MUSIC_SERVICE_WIIM_DELAY_MS`(기본 0) 적용.
  정지·곡 정보 없음(라인 입력 등)·연결 실패 시 마이크 인식(Shazam/AudD)으로 자동 복귀, 실패 시 2→10초 백오프.
- 서버 인증서 고정(검증 유지, CN 검사만 생략: 인증서 CN이 www.linkplay.com). 만료 2028-11-11 — 펌웨어 갱신으로 바뀌면 `certs/wiim_server.pem` 교체 필요.
- 설정: NVS music/wiim_host, USB `WIIM {"host":"…"}`, `python tools/set_wiim.py 10.0.1.5`(`--clear`로 해제).
- 실기: Spotify 재생 "10/10 – MRCH" → `SERVICE_TRACK … lyrics=1 art=1 status=WiiM · 시간 가사`, render 31~35fps.
- 남은 일: 화면에서 가사 싱크 육안 확인(필요 시 WIIM_DELAY_MS 조정), 곡 넘김/일시정지/탐색 동작 확인, WiiM IP 바뀜 대비(DHCP 예약 또는 mDNS 해석).
- 실기 싱크: 사용자 "가사가 3초 빠름". WiiM curpos는 0.1초 단위로 정확(맥에서 16회 측정, 실제 시간과 ±0.1초)하므로
  출력 지연 또는 LRCLIB 가사 버전 차이로 판단. WiiM 지연을 NVS music/wiim_delay(기본 Kconfig 0)로 옮겨 **+3000ms 저장**.
  설정 화면 '가사 지연' ±0.1초 버튼은 WiiM 재생 중이면 WiiM 지연을 조정("가사 지연(WiiM)"), 아니면 기존 마이크용 지연(+6400) 조정.
  `python tools/set_wiim.py --delay-ms 3000`으로도 설정. 곡마다 가사 버전이 달라 차이가 날 수 있음.
- 2차 싱크 신고 "10초 빠름" 조사: 보드 위치와 WiiM curpos 동시 비교 → 0.3초 이내 일치(203.97 s vs 203.7 s). 원인은 해당 곡
  ("잘 지내자, 우리")이 LRCLIB에 **일반(시간 없는) 가사**만 있어 인식 시점부터 5초/줄로 넘어간 것.
  수정: get이 일반 가사만 주면 search로 시간 가사 항목을 한 번 더 찾음. 그래도 일반 가사면 WiiM의 정확한 위치/길이로
  곡 전체에 비례해 줄을 넘김. WiiM 곡에는 이전 AudD 대체 표기를 쓰지 않도록 초기화. CONTROL DIAG에 SERVICE_POS(raw 위치, exact, wiim_delay, 줄 수) 추가.
  실기: "The Ultimate Sin – Ozzy Osbourne" 시간 가사 수신(33줄), 위치 85.0 s.
- 3차 싱크 신고: "The Ultimate Sin"은 +3000ms에서 "가사가 3초 늦음" → 이 곡은 지연 0이 맞음. 앞 곡 "10/10"은 0에서 3초 빠름.
  즉 WiiM 위치는 정확하고 **곡마다 LRCLIB 가사 시간이 ±3초 정도 다름**(출력 지연 아님). WiiM 지연을 0으로 되돌림.
  곡별 차이를 줄이려면 곡 단위 보정(설정 버튼이 현재 곡에만 적용, 최근 20곡 캐시에 기억)을 검토.

## 2026-12-14 — 정보 없는 음악이면 자동 '미터' 화면

- 요청: 마이크로 음악이 들리는데 곡 정보·앨범 아트·가사가 모두 없으면 자동으로 미터만 표시.
- `music_ui.c`: `shown_screen()`가 화면 배치를 결정. 무음 타이머(지속 소리 EMA)가 음악으로 판단하고 정보가 없는 상태가 3초 지속되면
  `auto_meter` → 미터 화면, 제목 "미터 (자동)". 저장된 cfg.screen은 바꾸지 않음. 곡 정보/아트/가사가 생기거나 음악이 멈추면 즉시 원래 화면.
  자동 미터 중 사용자가 화면을 바꾸면 다음 곡(track_id 변경) 또는 무음까지 자동 전환 중지. 설정 화면·잠자기 중에는 동작 안 함.
- 실기: WiiM 주소를 잠시 지우고 재시작 → 음악 시작 3초 뒤 "Auto meter on"(저장 화면=가사 집중 유지),
  WiiM 주소 복원 → 곡 수신 즉시 "Auto meter off", 원래 화면 복귀. WiiM 주소 10.0.1.5·지연 0 복원 확인.

## 2026-12-14 — 가사 집중: 현재 줄을 들어가는 가장 큰 글씨로

- `ui_font.c`: 64/80/96/120px Pretendard를 처음 필요할 때 생성(LVGL 태스크 전용, 이후 캐시). 잠자기 시계 120px도 같은 경로.
- `music_ui.c` 가사 집중: 현재 줄 칸 1200×360(y 150~510). 줄이 바뀔 때마다 120→96→80→64→48→32 순으로
  `lv_text_get_size`(줄바꿈 포함)를 재서 칸에 들어가는 가장 큰 크기 선택, 세로 가운데 정렬. 이전/다음 줄은 32px로 칸 위·아래,
  앨범 아트 130px·제목은 아래(y 590/640)로 이동. 줄 전환 슬라이드 애니메이션 유지.
- 실기: 업로드 후 가사 집중 화면에서 WiiM 시간 가사 표시 중 오류·패닉 없음(정지 화면이라 render fps는 낮은 것이 정상).

## 다음 업데이트 예정 — 가사 큰 글씨 볼드체 (사용자 요청, 2026-12-14 보류)

- 계획: Pretendard-Bold.ttf(약 2.7MB, OFL, orioncactus/pretendard v1.3.9 `dist/public/static/alternative/`)를
  앱(남은 약 1.6MB)에 넣지 않고, 비어 있는 storage(9MB, 코드에서 미사용)를 `fonts` 4MB(0x610000, data 서브타입 0x40) + `storage` 5MB로 나눠 원본 TTF를 기록.
  런타임에 esp_partition_find("fonts") + esp_partition_mmap → lv_tiny_ttf_create_data로 64~120px(가사 집중 현재 줄)만 볼드 사용.
  nvs/phy/factory/coredump 오프셋은 그대로라 설정·자격 증명 유지. 파티션 표+폰트 영역 기록은 전체 flash 필요.
- 필요한 승인: 폰트 다운로드, 파티션 표 변경(둘 다 사용자 확인 후). tools/build_font.py에 Bold 설치/검증 추가.

## 2026-12-14 — 디지털(스펙트럼) 미터가 움직이지 않던 문제 수정

- 증상(사용자): 디지털 미터가 움직이지 않음. 로그상 스펙트럼 값(약 50Hz 갱신)과 계산된 켜진 칸 수는 정상.
- 진단 도구 추가: `CONTROL SCREENSHOT` → UI가 다음 프레임에 lv_snapshot(1/4 크기 320×200 RGB565)을 시리얼로 출력,
  `python tools/screenshot.py out.png`로 PNG 저장. CONFIG_LV_USE_SNAPSHOT=y.
- 캡처 결과: 모든 막대·L/R 막대가 꼭대기까지 켜진 채 고정. 원인: 성능 개선 때 쓴 `lv_draw_image(tile=1, image_area)`가
  coords로 자르지 않고 비트맵 전체를 그림(레이어 클립으로만 잘림). 수정: 그리기 작업을 추가하는 동안만
  `layer->_clip_area`를 막대 영역으로 좁힘(lv_draw.h 문서상 허용된 사용), 원본 위치에 전체 이미지를 그림.
- 수정 후 캡처 2장: 막대 높이가 소리에 따라 달라지고 피크 캡이 떨어짐 확인. 조용할 때 20k 막대만 높던 것은 20kHz 초과 잡음 →
  맨 위 대역 상한을 20kHz로 제한. 호스트 테스트 통과.
- UI 5초 로그에 `spectrum seq/max_band/rms/ref/lit` 진단 줄 추가.
