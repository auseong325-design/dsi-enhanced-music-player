.section .rodata.ds_skins,"a"
.balign 4
.global builtin_skins
builtin_skins:
.word lagoon,amp,tape,luna,end_skins
lagoon: .incbin "ntr/skins/lagoon.dsk"
amp: .incbin "ntr/skins/classicamp.dsk"
tape: .incbin "ntr/skins/tape.dsk"
luna: .incbin "ntr/skins/luna.dsk"
end_skins:
