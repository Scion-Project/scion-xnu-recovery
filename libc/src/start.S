// SPDX-License-Identifier: MIT-0
// The entry point and the system call doors of the recovery's binaries (arm64 XNU, static, LC_UNIXTHREAD).
// XNU's arm64 convention: the call number in x16, `svc #0x80`; on failure the carry flag is set and x0 is the errno.
	.text
	.p2align 2
	.globl _start
_start:
	ldr	x0, [sp]		// argc
	add	x1, sp, #8		// argv
	add	x2, x1, x0, lsl #3
	add	x2, x2, #8		// envp: after argv's NULL
	mov	x29, #0
	mov	x30, #0
	and	sp, x1, #~15
	bl	_sxr_start
	b	.

	// long sxr_syscall(long n, long a, long b, long c, long d, long e, long f): the result, or -errno
	.globl _sxr_syscall
	.p2align 2
_sxr_syscall:
	mov	x16, x0
	mov	x0, x1
	mov	x1, x2
	mov	x2, x3
	mov	x3, x4
	mov	x4, x5
	mov	x5, x6
	svc	#0x80
	b.cs	1f
	ret
1:	neg	x0, x0
	ret

	// int sxr_fork(void): 0 in the child, the child's pid in the parent, or -errno.
	// XNU returns the parent's pid in x0 in both and sets x1 to 1 in the child.
	.globl _sxr_fork
	.p2align 2
_sxr_fork:
	mov	x16, #2
	svc	#0x80
	b.cs	1f
	cbz	x1, 2f
	mov	x0, #0
2:	ret
1:	neg	x0, x0
	ret

	// int sxr_pipe(int fds[2]): 0, or -errno. XNU's pipe returns the two descriptors in x0 and x1.
	.globl _sxr_pipe
	.p2align 2
_sxr_pipe:
	str	x0, [sp, #-16]!
	mov	x16, #42
	svc	#0x80
	b.cs	1f
	ldr	x9, [sp], #16
	str	w0, [x9]
	str	w1, [x9, #4]
	mov	x0, #0
	ret
1:	add	sp, sp, #16
	neg	x0, x0
	ret
