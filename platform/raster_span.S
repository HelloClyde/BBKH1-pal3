/* Optional exact scalar span for the opaque 64/128 tiled map path.
 * Ordinary MIPS32 Release-1 instructions only. No MXU, CP0, IRQ or MMIO use.
 * The descriptor owns distinct color/depth arrays and an immutable texture.
 * All arithmetic wraps as u32; depth compares sign-extended Q16 z unsigned.
 */
#if defined(PAL3_SCALAR_SPAN) && PAL3_SCALAR_SPAN
.set mips32
.set noreorder
.section .text.pal3_scalar_tiled_span,"ax",@progbits
.global pal3_scalar_tiled_span
.type pal3_scalar_tiled_span,@function
.macro scalar_pixel offset
 lhu $v0,\offset($a2)
 sra $v1,$t0,16
 sltu $v0,$v1,$v0
 beqz $v0,9f
 srl $s0,$t1,20
 srl $s1,$t2,17
 and $s0,$s0,$t8
 and $s1,$s1,$t9
 or $s0,$s0,$s1
 addu $s0,$a3,$s0
 lhu $s0,0($s0)
 sh $v1,\offset($a2)
 sh $s0,\offset($a1)
9:
 addu $t0,$t0,$t3
 addu $t1,$t1,$t4
 addu $t2,$t2,$t5
 or $t1,$t1,$t6
 or $t2,$t2,$t7
.endm
pal3_scalar_tiled_span:
 addiu $sp,$sp,-16
 sw $s0,0($sp)
 sw $s1,4($sp)
 /* {color,depth,texture,count,z,u,v,dz,du,dv,ugap,vgap,umask,vmask} */
 lw $a1,0($a0)
 lw $a2,4($a0)
 lw $a3,8($a0)
 lw $t0,16($a0)
 lw $t1,20($a0)
 lw $t2,24($a0)
 lw $t3,28($a0)
 lw $t4,32($a0)
 lw $t5,36($a0)
 lw $t6,40($a0)
 lw $t7,44($a0)
 lw $t8,48($a0)
 lw $t9,52($a0)
 lw $a0,12($a0)
 sltiu $v0,$a0,4
 bnez $v0,2f
 nop
1:
 .irp offset,0,2,4,6
 scalar_pixel \offset
 .endr
 addiu $a0,$a0,-4
 sltiu $v0,$a0,4
 addiu $a1,$a1,8
 beqz $v0,1b
 addiu $a2,$a2,8
2:
 beqz $a0,4f
 nop
3:
 scalar_pixel 0
 addiu $a0,$a0,-1
 addiu $a1,$a1,2
 bnez $a0,3b
 addiu $a2,$a2,2
4:
 lw $s0,0($sp)
 lw $s1,4($sp)
 jr $ra
 addiu $sp,$sp,16
.size pal3_scalar_tiled_span,.-pal3_scalar_tiled_span
#endif
