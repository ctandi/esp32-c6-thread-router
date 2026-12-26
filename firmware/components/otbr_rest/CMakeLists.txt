idf_component_register(SRCS "otbr_rest.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES http_server lwip util events thread_br)
