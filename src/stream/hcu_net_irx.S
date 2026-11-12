/* Images and DMA padding are mapped for the entire EE lifetime. */
    .section .rodata.hcu_net_irx,"a",@progbits
    .balign 64
    .global hcu_net_dev9_start, hcu_net_dev9_size
hcu_net_dev9_start:
    .incbin HCU_NET_DEV9_IRX
hcu_net_dev9_end:
    .balign 16
hcu_net_dev9_size:
    .long hcu_net_dev9_end-hcu_net_dev9_start
    .balign 64
    .global hcu_net_netman_start, hcu_net_netman_size
hcu_net_netman_start:
    .incbin HCU_NET_NETMAN_IRX
hcu_net_netman_end:
    .balign 16
hcu_net_netman_size:
    .long hcu_net_netman_end-hcu_net_netman_start
    .balign 64
    .global hcu_net_smap_start, hcu_net_smap_size
hcu_net_smap_start:
    .incbin HCU_NET_SMAP_IRX
hcu_net_smap_end:
    .balign 16
hcu_net_smap_size:
    .long hcu_net_smap_end-hcu_net_smap_start
