    .section .rodata.hcu_net_prelude,"a",@progbits
    .balign 64
    .global hcu_pre_iomanx_start, hcu_pre_iomanx_size
hcu_pre_iomanx_start:
    .incbin HCU_PRE_IOMANX_IRX
hcu_pre_iomanx_end:
    .balign 16
hcu_pre_iomanx_size:
    .long hcu_pre_iomanx_end-hcu_pre_iomanx_start
    .balign 64
    .global hcu_pre_filexio_start, hcu_pre_filexio_size
hcu_pre_filexio_start:
    .incbin HCU_PRE_FILEXIO_IRX
hcu_pre_filexio_end:
    .balign 16
hcu_pre_filexio_size:
    .long hcu_pre_filexio_end-hcu_pre_filexio_start
    .balign 64
    .global hcu_pre_libsd_start, hcu_pre_libsd_size
hcu_pre_libsd_start:
    .incbin HCU_PRE_LIBSD_IRX
hcu_pre_libsd_end:
    .balign 16
hcu_pre_libsd_size:
    .long hcu_pre_libsd_end-hcu_pre_libsd_start
    .balign 64
    .global hcu_pre_sdrdrv_start, hcu_pre_sdrdrv_size
hcu_pre_sdrdrv_start:
    .incbin HCU_PRE_SDRDRV_IRX
hcu_pre_sdrdrv_end:
    .balign 16
hcu_pre_sdrdrv_size:
    .long hcu_pre_sdrdrv_end-hcu_pre_sdrdrv_start
    .balign 64
    .global hcu_pre_sio2man_start, hcu_pre_sio2man_size
hcu_pre_sio2man_start:
    .incbin HCU_PRE_SIO2MAN_IRX
hcu_pre_sio2man_end:
    .balign 16
hcu_pre_sio2man_size:
    .long hcu_pre_sio2man_end-hcu_pre_sio2man_start
    .balign 64
    .global hcu_pre_padman_start, hcu_pre_padman_size
hcu_pre_padman_start:
    .incbin HCU_PRE_PADMAN_IRX
hcu_pre_padman_end:
    .balign 16
hcu_pre_padman_size:
    .long hcu_pre_padman_end-hcu_pre_padman_start
    .balign 64
    .global hcu_pre_mcman_start, hcu_pre_mcman_size
hcu_pre_mcman_start:
    .incbin HCU_PRE_MCMAN_IRX
hcu_pre_mcman_end:
    .balign 16
hcu_pre_mcman_size:
    .long hcu_pre_mcman_end-hcu_pre_mcman_start
