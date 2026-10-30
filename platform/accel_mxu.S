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

#if defined(PAL3_MXU_RASTER) && PAL3_MXU_RASTER
/* Four exact depth lanes. The existing 80-byte state frame also has room
 * for six callee-saved GPRs because this bounded leaf uses XR1..XR13 only. */
.macro raster_advance a,d
 /* Release-1 D32ACC: both destinations add XR12 + XR0. */
 .word (0x70000019 | (\d<<18) | (12<<10) | (\a<<6))
.endm
.macro raster_depthmask dest,newdepth,offset
 lw $t6,\offset($a1)
 or \dest,$t6,$t7
 and $t0,\newdepth,$t2
 subu \dest,\dest,$t0
 subu \dest,\dest,$t5
 or \dest,\dest,$t6
 nor $t0,\newdepth,$zero
 and \dest,\dest,$t0
 and \dest,\dest,$t7
.endm
.macro raster_sample offset,ushift,umask,vmask
 srl $t0,$s0,21
 andi $t0,$t0,7
 srl $t1,$s0,18
 andi $t1,$t1,\umask
 or $t0,$t0,$t1
 srl $t1,$s1,18
 andi $t1,$t1,56
 or $t0,$t0,$t1
 srl $t1,$s1,\ushift
 andi $t1,$t1,\vmask
 or $t0,$t0,$t1
 sll $t0,$t0,1
 addu $t0,$t0,$a2
 lhu $t0,0($t0)
 sh $t0,\offset($a0)
.endm
.macro raster_step_uv
 addu $s0,$s0,$s2
 addu $s1,$s1,$s3
.endm
.macro raster_leaf name,ushift,umask,vmask
.global \name
.type \name,@function
\name:
 begin_mxu 13
 sw $s0,52($sp)
 sw $s1,56($sp)
 sw $s2,60($sp)
 sw $s3,64($sp)
 sw $s4,68($sp)
 sw $s5,72($sp)
 lw $t0,108($sp)
 lw $s0,100($sp)
 lw $s1,104($sp)
 lw $s2,4($t0)
 lw $s3,8($t0)
 lw $t1,0($t0)
 lw $v0,96($sp)
 sll $s4,$s2,2
 sll $s5,$s3,2
 xi 1,2
 addu $v0,$v0,$t1
 xi 2,2
 addu $v0,$v0,$t1
 xi 3,2
 addu $v0,$v0,$t1
 xi 4,2
 sll $t1,$t1,2
 xi 12,9
 lui $t7,0x8000
 ori $t7,$t7,0x8000
 lui $t2,0x7fff
 ori $t2,$t2,0x7fff
 lui $t5,1
 ori $t5,$t5,1
.Lraster_group\@:
 shuf 5,2,1,0,3
 shuf 6,4,3,0,3
 /* Keep one independent instruction between packed producers and reads. */
 lw $t6,0($a1)
 xm 5,11
 xm 6,12
 raster_depthmask $v0,$t3,0
 raster_depthmask $v1,$t4,4
 or $t0,$v0,$v1
 beqz $t0,.Lraster_hidden\@
 nop
 and $t0,$v0,$v1
 bne $t0,$t7,.Lraster_mixed\@
 nop
 raster_sample 0,\ushift,\umask,\vmask
 raster_step_uv
 raster_sample 2,\ushift,\umask,\vmask
 raster_step_uv
 raster_sample 4,\ushift,\umask,\vmask
 raster_step_uv
 raster_sample 6,\ushift,\umask,\vmask
 raster_step_uv
 xs 5,5,0
 xs 6,5,4
 b .Lraster_advance\@
 nop
.Lraster_mixed\@:
 andi $t0,$v0,0x8000
 beqz $t0,.Lraster_skip0\@
 nop
 raster_sample 0,\ushift,\umask,\vmask
 sh $t3,0($a1)
.Lraster_skip0\@:
 raster_step_uv
 srl $v0,$v0,16
 andi $t0,$v0,0x8000
 beqz $t0,.Lraster_skip1\@
 nop
 raster_sample 2,\ushift,\umask,\vmask
 srl $t0,$t3,16
 sh $t0,2($a1)
.Lraster_skip1\@:
 raster_step_uv
 andi $t0,$v1,0x8000
 beqz $t0,.Lraster_skip2\@
 nop
 raster_sample 4,\ushift,\umask,\vmask
 sh $t4,4($a1)
.Lraster_skip2\@:
 raster_step_uv
 srl $v1,$v1,16
 andi $t0,$v1,0x8000
 beqz $t0,.Lraster_skip3\@
 nop
 raster_sample 6,\ushift,\umask,\vmask
 srl $t0,$t4,16
 sh $t0,6($a1)
.Lraster_skip3\@:
 raster_step_uv
 b .Lraster_advance\@
 nop
.Lraster_hidden\@:
 addu $s0,$s0,$s4
 addu $s1,$s1,$s5
.Lraster_advance\@:
 raster_advance 1,2
 raster_advance 3,4
 addiu $a0,$a0,8
 addiu $a1,$a1,8
 addiu $a3,$a3,-4
 bnez $a3,.Lraster_group\@
 nop
 lw $s0,52($sp)
 lw $s1,56($sp)
 lw $s2,60($sp)
 lw $s3,64($sp)
 lw $s4,68($sp)
 lw $s5,72($sp)
 end_mxu 13
.size \name,.-\name
.endm
raster_leaf pal3_mxu_tile_span64,15,448,3584
raster_leaf pal3_mxu_tile_span128,14,960,15360
#endif

.word 0x50334d59
