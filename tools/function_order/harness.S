// Start code and system calls of the simulator, see systemCall in sim.cpp

	.set noreorder
	.set noat

	.globl _start
	.ent _start
_start:
	la		$gp, _gp
	la		$sp, 0x0bfff000

	// Run the constructors, last one first
	li		$v0, 13
	syscall
	move	$s0, $v0
	move	$s1, $v1
1:	beq		$s0, $s1, 2f
	nop
	addiu	$s1, $s1, -4
	lw		$t9, 0($s1)
	jalr	$t9
	nop
	b		1b
	nop

2:	li		$v0, 8
	syscall
	move	$a0, $v0
	jal		main
	move	$a1, $v1
	move	$a0, $v0
	li		$v0, 1
	syscall
	.end _start

#define SYSTEM_CALL(name, number) \
	.globl name; .ent name; name: li $v0, number; syscall; jr $ra; nop; .end name

SYSTEM_CALL(_exit, 1)
SYSTEM_CALL(_open, 2)
SYSTEM_CALL(_close, 3)
SYSTEM_CALL(_read, 4)
SYSTEM_CALL(_write, 5)
SYSTEM_CALL(_lseek, 6)
SYSTEM_CALL(_sbrk, 7)
SYSTEM_CALL(sim_mark, 9)
SYSTEM_CALL(sceGeListEnQueue, 10)
SYSTEM_CALL(sceGeListUpdateStallAddr, 11)
SYSTEM_CALL(sceGeListSync, 12)
SYSTEM_CALL(sceGeDrawSync, 12)

	.globl _init, _fini
_init:
_fini:
	jr		$ra
	nop

	// Must fail: the C library would use the size of a buffer that isn't there
	.globl _fstat
_fstat:
	jr		$ra
	li		$v0, -1

	// All functions in stubs.txt
	.globl stub0
stub0:
	jr		$ra
	move	$v0, $zero
