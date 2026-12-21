idf_component_register(SRCS "tailscale_mgr.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES microlink nvs_flash esp_netif heap)
