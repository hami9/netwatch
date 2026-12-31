	.text
	.globl monitor_now_ns
	.type monitor_now_ns, @function
monitor_now_ns:
	pushq %rbp
	movq %rsp, %rbp
	subq $32, %rsp
	movq %rdi, -24(%rbp)

	movl $1, %edi
	leaq -16(%rbp), %rsi
	call clock_gettime@PLT
	testl %eax, %eax
	jne .Lclock_error

	movq -16(%rbp), %rax
	imulq $1000000000, %rax, %rax
	addq -8(%rbp), %rax
	movq -24(%rbp), %rdx
	movq %rax, (%rdx)
	xorl %eax, %eax
	leave
	ret
.Lclock_error:
	leave
	ret
	.size monitor_now_ns, .-monitor_now_ns

	.globl monitor_deadline_ns
	.type monitor_deadline_ns, @function
monitor_deadline_ns:
	movl %esi, %eax
	imulq $1000000, %rax, %rax
	addq %rdi, %rax
	ret
	.size monitor_deadline_ns, .-monitor_deadline_ns

	.globl monitor_remaining_ms
	.type monitor_remaining_ms, @function
monitor_remaining_ms:
	cmpq %rsi, %rdi
	jae .Ldeadline_reached

	movq %rsi, %rax
	subq %rdi, %rax
	movl $1000000, %ecx
	xorl %edx, %edx
	divq %rcx
	testq %rdx, %rdx
	jz .Lremaining_ready
	incq %rax
.Lremaining_ready:
	ret
.Ldeadline_reached:
	xorl %eax, %eax
	ret
	.size monitor_remaining_ms, .-monitor_remaining_ms

	.globl monitor_elapsed_ns
	.type monitor_elapsed_ns, @function
monitor_elapsed_ns:
	movq %rsi, %rax
	subq %rdi, %rax
	ret
	.size monitor_elapsed_ns, .-monitor_elapsed_ns

	.equ EINTR, 4
	.equ EINPROGRESS, 115
	.equ SOL_SOCKET, 1
	.equ SO_ERROR, 4
	.equ POLLOUT, 4

	.globl monitor_try_connect
	.type monitor_try_connect, @function
monitor_try_connect:
	pushq %rbp
	movq %rsp, %rbp
	pushq %rbx
	pushq %r12
	pushq %r13
	pushq %r14
	pushq %r15
	subq $24, %rsp

	movq %rdi, %r12
	movl %esi, %r13d
	movl %edx, %r14d
	movq %rcx, %rbx

	movzwl 0(%r12), %edi
	movl %r14d, %esi
	xorl %edx, %edx
	call socket@PLT
	testl %eax, %eax
	js .Lsocket_failed
	movl %eax, %r15d

	movl %r15d, %edi
	movq %r12, %rsi
	movl %r13d, %edx
	call connect@PLT
	testl %eax, %eax
	jz .Lconnected
	call __errno_location@PLT
	cmpl $EINPROGRESS, (%rax)
	jne .Lnetwork_error

.Lpoll_again:
	leaq -56(%rbp), %rdi
	call monitor_now_ns
	testl %eax, %eax
	jne .Lconnect_clock_error

	movq -56(%rbp), %rdi
	movq %rbx, %rsi
	call monitor_remaining_ms
	testl %eax, %eax
	jz .Ltimeout

	movl %r15d, -48(%rbp)
	movw $POLLOUT, -44(%rbp)
	movw $0, -42(%rbp)
	leaq -48(%rbp), %rdi
	movl $1, %esi
	movl %eax, %edx
	call poll@PLT
	testl %eax, %eax
	jg .Lpoll_ready
	jz .Ltimeout

	call __errno_location@PLT
	cmpl $EINTR, (%rax)
	je .Lpoll_again
	jmp .Lnetwork_error

.Lpoll_ready:
	movl $0, -60(%rbp)
	movl $4, -64(%rbp)
	movl %r15d, %edi
	movl $SOL_SOCKET, %esi
	movl $SO_ERROR, %edx
	leaq -60(%rbp), %rcx
	leaq -64(%rbp), %r8
	call getsockopt@PLT
	testl %eax, %eax
	jne .Lnetwork_error
	cmpl $0, -60(%rbp)
	jne .Lsocket_error

.Lconnected:
	movl %r15d, %edi
	call close@PLT
	movl $1, %eax
	jmp .Lconnect_exit

.Lsocket_failed:
	xorl %eax, %eax
	jmp .Lconnect_exit

.Lnetwork_error:
	call __errno_location@PLT
	movl (%rax), %r14d
	xorl %r13d, %r13d
	jmp .Lclose_restore_errno

.Lsocket_error:
	movl -60(%rbp), %r14d
	xorl %r13d, %r13d
	jmp .Lclose_restore_errno

.Lconnect_clock_error:
	call __errno_location@PLT
	movl (%rax), %r14d
	movl $-2, %r13d
	jmp .Lclose_restore_errno

.Lclose_restore_errno:
	movl %r15d, %edi
	call close@PLT
	call __errno_location@PLT
	movl %r14d, (%rax)
	movl %r13d, %eax
	jmp .Lconnect_exit

.Ltimeout:
	movl %r15d, %edi
	call close@PLT
	movl $-1, %eax

.Lconnect_exit:
	addq $24, %rsp
	popq %r15
	popq %r14
	popq %r13
	popq %r12
	popq %rbx
	leave
	ret
	.size monitor_try_connect, .-monitor_try_connect

	.section .note.GNU-stack,"",@progbits
