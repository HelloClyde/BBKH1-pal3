/* Original PAL3 JZ4740 MXU1 kernels. No firmware/OS call in a critical leaf.
 * Arithmetic uses packed signed halfword MACs; colors preserve all RGB565 bits.
 * ISA encodings verified against the JZ4740 kernels and QEMU MXU translator. */
.set mips32
.set noreorder
.macro xi x,g
 .word (0x7000002f | (\g<<16) | (\x<<6))
.endm
.macro xm x,g
 .word (0x7000002e | (\g<<16) | (\x<<6))
.endm
.macro xl x,g,o
 .word (0x70000010 | (\g<<21) | (((\o/4)&1023)<<10) | (\x<<6))
.endm
.macro xs x,g,o
 .word (0x70000011 | (\g<<21) | (((\o/4)&1023)<<10) | (\x<<6))
.endm
.macro shift op,a,b,c,d,n
 .word (0x70000000 | \op | (\n<<22) | (\d<<18) | (\c<<14) | (\b<<10) | (\a<<6))
.endm
.macro shuf a,b,c,d,n
 .word (0x7000003d | (\n<<24) | (\d<<18) | (\c<<14) | (\b<<10) | (\a<<6))
.endm
.macro begin_mxu used=15
 addiu $sp,$sp,-80
 mfc0 $t8,$12
 nop
 li $t0,-2
 and $t0,$t0,$t8
 mtc0 $t0,$12
 nop
 nop
 nop
 xm 16,25
 ori $t0,$t9,1
 xi 16,8
 nop
 nop
 nop
 .irp r,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
 .if \r <= \used
 xm \r,8
 sw $t0,((\r-1)*4)($sp)
 .endif
 .endr
.endm
.macro end_mxu used=15
 .irp r,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
 .if \r <= \used
 lw $t0,((\r-1)*4)($sp)
 xi \r,8
 .endif
 .endr
 xi 16,25
 mtc0 $t8,$12
 nop
 nop
 nop
 jr $ra
 addiu $sp,$sp,80
.endm
.section .text.pal3_mxu,"ax",@progbits
.word 0x50334d58
.global pal3_mxu_dot_pairs
.type pal3_mxu_dot_pairs,@function
pal3_mxu_dot_pairs:
 begin_mxu
 .irp r,7,8,9,10,11,12,13,14,15
 xl \r,6,((\r-7)*4)
 .endr
1:
 xl 3,5,0
 xl 4,5,4
 xl 5,5,8
 .set row,0
 .rept 3
 xi 1,0
 xi 2,0
 .word (0x7000000a | (2<<18) | ((7+row*3)<<14) | (3<<10) | (1<<6))
 .word (0x7000000a | (2<<18) | ((8+row*3)<<14) | (4<<10) | (1<<6))
 .word (0x7000000a | (2<<18) | ((9+row*3)<<14) | (5<<10) | (1<<6))
 xs 2,4,(row*8)
 xs 1,4,(row*8+4)
 .set row,row+1
 .endr
 addiu $a1,$a1,12
 addiu $a0,$a0,24
 addiu $a3,$a3,-1
 bnez $a3,1b
 nop
 end_mxu
.size pal3_mxu_dot_pairs,.-pal3_mxu_dot_pairs

.global pal3_mxu_rgb_row
.type pal3_mxu_rgb_row,@function
pal3_mxu_rgb_row:
 begin_mxu 11
 lui $t0,1
 ori $t0,$t0,1
 xi 11,8
2:
 xl 1,5,0
 xl 2,5,4
 shift 0x35,3,1,2,4,11
 shift 0x34,3,3,4,4,3
 shift 0x34,5,1,2,6,5
 shift 0x35,5,5,6,6,10
 shift 0x34,5,5,6,6,2
 shift 0x34,1,1,2,2,11
 shift 0x35,1,1,2,2,8
 /* Add exact low-bit replication inside each 16-bit lane. */
 .irp r,3,5,1
 .if \r == 5
 shift 0x35,9,\r,(\r+1),10,6
 .else
 shift 0x35,9,\r,(\r+1),10,5
 .endif
 .word (0x7000000c | (\r<<18) | (11<<14) | (\r<<10) | (9<<6))
 .word (0x7000000c | ((\r+1)<<18) | (11<<14) | ((\r+1)<<10) | (10<<6))
 .endr
 shuf 0,5,1,7,2
 shuf 0,6,2,8,2
 shuf 5,3,7,1,3
 shuf 6,4,8,2,3
 xs 1,4,0
 xs 5,4,4
 xs 2,4,8
 xs 6,4,12
 addiu $a0,$a0,16
 addiu $a1,$a1,8
 addiu $a2,$a2,-4
 bnez $a2,2b
 nop
 end_mxu 11
.size pal3_mxu_rgb_row,.-pal3_mxu_rgb_row

#if defined(PAL3_FUSED_PRESENT) && PAL3_FUSED_PRESENT
.global pal3_mxu_rgb_row_copy
.type pal3_mxu_rgb_row_copy,@function
pal3_mxu_rgb_row_copy:
 begin_mxu 11
 lui $t0,1
 ori $t0,$t0,1
 xi 11,8
2:
 xl 1,5,0
 xl 2,5,4
 /* Save original packed RGB565 before any channel shift changes XR1/2. */
 xs 1,7,0
 xs 2,7,4
 shift 0x35,3,1,2,4,11
 shift 0x34,3,3,4,4,3
 shift 0x34,5,1,2,6,5
 shift 0x35,5,5,6,6,10
 shift 0x34,5,5,6,6,2
 shift 0x34,1,1,2,2,11
 shift 0x35,1,1,2,2,8
 /* Add exact low-bit replication inside each 16-bit lane. */
 .irp r,3,5,1
 .if \r == 5
 shift 0x35,9,\r,(\r+1),10,6
 .else
 shift 0x35,9,\r,(\r+1),10,5
 .endif
 .word (0x7000000c | (\r<<18) | (11<<14) | (\r<<10) | (9<<6))
 .word (0x7000000c | ((\r+1)<<18) | (11<<14) | ((\r+1)<<10) | (10<<6))
 .endr
 shuf 0,5,1,7,2
 shuf 0,6,2,8,2
 shuf 5,3,7,1,3
 shuf 6,4,8,2,3
 xs 1,4,0
 xs 5,4,4
 xs 2,4,8
 xs 6,4,12
 addiu $a0,$a0,16
 addiu $a1,$a1,8
 addiu $a3,$a3,8
 addiu $a2,$a2,-4
 bnez $a2,2b
 nop
 end_mxu 11
.size pal3_mxu_rgb_row_copy,.-pal3_mxu_rgb_row_copy
#endif


.global pal3_mxu_clear_row
.type pal3_mxu_clear_row,@function
pal3_mxu_clear_row:
 begin_mxu 2
 xi 1,6
 li $t0,-1
 xi 2,8
3:
 .irp o,0,4,8,12,16,20,24,28
 xs 1,4,\o
 xs 2,5,\o
 .endr
 addiu $a0,$a0,32
 addiu $a1,$a1,32
 addiu $a3,$a3,-16
 bnez $a3,3b
 nop
 end_mxu 2
.size pal3_mxu_clear_row,.-pal3_mxu_clear_row
.macro butterfly base,stride,normalize
 xl 1,4,\base
 xl 2,4,(\base+\stride)
 xl 3,4,(\base+2*\stride)
 xl 4,4,(\base+3*\stride)
 /* One exact 32-bit sum/difference butterfly; no 16-bit truncation. */
 .word (0x71000018 | (6<<18) | (3<<14) | (1<<10) | (5<<6))
 shift 0x33,7,2,4,8,1
 .word (0x72000018 | (4<<14) | (7<<10) | (9<<6))
 .word (0x70000018 | (8<<14) | (2<<10) | (10<<6))
 .word (0x71000018 | (4<<18) | (10<<14) | (5<<10) | (1<<6))
 .word (0x71000018 | (3<<18) | (9<<14) | (6<<10) | (2<<6))
 .if \normalize
 shift 0x33,1,1,2,2,6
 shift 0x33,3,3,4,4,6
 .endif
 xs 1,4,\base
 xs 2,4,(\base+\stride)
 xs 3,4,(\base+2*\stride)
 xs 4,4,(\base+3*\stride)
.endm
.global pal3_mxu_idct4
.type pal3_mxu_idct4,@function
pal3_mxu_idct4:
 begin_mxu 10
 /* DC offset distributes exactly to all samples, including odd AC values. */
 lw $t0,0($a0)
 addiu $t0,$t0,32
 sw $t0,0($a0)
 butterfly 0,4,0
 butterfly 16,4,0
 butterfly 32,4,0
 butterfly 48,4,0
 butterfly 0,16,1
 butterfly 4,16,1
 butterfly 8,16,1
 butterfly 12,16,1
 end_mxu 10
.size pal3_mxu_idct4,.-pal3_mxu_idct4
.global pal3_mxu_reconstruct
.type pal3_mxu_reconstruct,@function
pal3_mxu_reconstruct:
 begin_mxu 4
4:
 lw $t0,0($a0)
 lw $t1,4($a0)
 lw $t2,8($a0)
 lw $t3,12($a0)
 lw $t4,16($a0)
 beqz $t2,6f
 nop
 .set rr,0
 .rept 4
 xl 1,10,(rr*16)
 xl 2,10,(rr*16+4)
 xl 3,10,(rr*16+8)
 xl 4,10,(rr*16+12)
 shift 0x32,1,2,1,0,0
 shift 0x32,2,4,3,0,0
 xl 3,9,0
 /* Expand four prediction bytes; add four signed residuals; saturate. */
 .word (0x7000001c | (3<<18) | (3<<10) | (4<<6))
 /* Independent packed adds avoid the incompatible POOL13 accumulator
  * selection observed on the physical H1. XR0 discards the second result. */
 .word (0x7000000e | (1<<14) | (3<<10) | (3<<6))
 .word (0x7000000e | (2<<14) | (4<<10) | (4<<6))
 .word (0x70180007 | (3<<14) | (4<<10) | (1<<6))
 xs 1,8,0
 addu $t0,$t0,$t3
 addu $t1,$t1,$t4
 .set rr,rr+1
 .endr
 b 7f
 nop
6:
 .rept 4
 xl 1,9,0
 xs 1,8,0
 addu $t0,$t0,$t3
 addu $t1,$t1,$t4
 .endr
7:
 addiu $a0,$a0,20
 addiu $a1,$a1,-1
 bnez $a1,4b
 nop
 end_mxu 4
.size pal3_mxu_reconstruct,.-pal3_mxu_reconstruct
.word 0x50334d59
