; The frame call keeps every argument register, whatever the game passes in it.
EXTERN FapsFrameTick:PROC
PUBLIC FapsFrameEntry0
PUBLIC FapsFrameEntry1
PUBLIC FapsFrameNext0
PUBLIC FapsFrameNext1

.data
FapsFrameNext0 QWORD 0
FapsFrameNext1 QWORD 0

.code
FrameEntry MACRO name, next
name PROC FRAME
    sub rsp, 0A8h
    .allocstack 0A8h
    .endprolog
    mov [rsp + 20h], rcx
    mov [rsp + 28h], rdx
    mov [rsp + 30h], r8
    mov [rsp + 38h], r9
    movups [rsp + 40h], xmm0
    movups [rsp + 50h], xmm1
    movups [rsp + 60h], xmm2
    movups [rsp + 70h], xmm3
    movups [rsp + 80h], xmm4
    movups [rsp + 90h], xmm5
    call FapsFrameTick
    mov rcx, [rsp + 20h]
    mov rdx, [rsp + 28h]
    mov r8, [rsp + 30h]
    mov r9, [rsp + 38h]
    movups xmm0, [rsp + 40h]
    movups xmm1, [rsp + 50h]
    movups xmm2, [rsp + 60h]
    movups xmm3, [rsp + 70h]
    movups xmm4, [rsp + 80h]
    movups xmm5, [rsp + 90h]
    add rsp, 0A8h
    jmp [next]
name ENDP
ENDM

FrameEntry FapsFrameEntry0, FapsFrameNext0
FrameEntry FapsFrameEntry1, FapsFrameNext1

; The game draws its HUD (minimap, trackers, prompts, markers) through renderHud(renderer, pass, first, last), which
; starts with cmp r8d,r9d / je: an empty range (last = first) draws nothing. While FapsHideHud is set the range is
; emptied. The entry touches no stack, so whatever comes next (the game, or another mod's route, such as Kliffhanger's
; during dialogue) still sees the game's own return address and arguments. Follows Kliffhanger's KhHud (by TAS-69).
PUBLIC FapsHudEntry
PUBLIC FapsHudNext
PUBLIC FapsHideHud

.data
FapsHudNext QWORD 0
FapsHideHud BYTE 0

.code
FapsHudEntry PROC
    cmp BYTE PTR [FapsHideHud], 0
    je draw
    mov r9d, r8d
draw:
    jmp QWORD PTR [FapsHudNext]
FapsHudEntry ENDP

END
