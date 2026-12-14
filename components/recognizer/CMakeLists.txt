idf_component_register(SRCS "wav.c" "pcm_prepare.c" "recog_retry.c" "pcm_resample.c" "shazam_parse.c" "wiim_parse.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES espressif__cjson)
