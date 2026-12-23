CROSS = /home/dan/toolchain/i686-elf-tools-linux/bin/i686-elf
AS = $(CROSS)-as
CC = $(CROSS)-gcc
LD = $(CROSS)-ld
NASM = nasm

CFLAGS = -ffreestanding -fno-stack-protector -mpreferred-stack-boundary=4

BUILD = build

KERNEL = $(BUILD)/kernel.elf
ISO = $(BUILD)/mutiso-os.iso

all: $(ISO)

$(BUILD)/boot.o: boot/boot.asm
	mkdir -p $(BUILD)
	$(NASM) -f elf32 boot/boot.asm -o build/boot.o

$(BUILD)/kernel.o: kernel/kernel.c drivers/pci/pci.h drivers/intel/intel_backlight.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/vga.o: drivers/vga.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/framebuffer.o: drivers/framebuffer.c drivers/framebuffer.h drivers/font.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/font.o: drivers/font.c drivers/font.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/i8042.o: drivers/i8042.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/console.o: drivers/console.c drivers/console.h drivers/framebuffer.h drivers/font.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/terminal.o: kernel/terminal.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/shell.o: kernel/shell.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/port.o: drivers/port.asm
	mkdir -p $(BUILD)
	$(NASM) -f elf32 drivers/port.asm -o build/port.o

$(BUILD)/pci.o: drivers/pci/pci.c drivers/pci/pci.h drivers/port.h memory/cpu.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/intel_backlight.o: drivers/intel/intel_backlight.c drivers/intel/intel_backlight.h drivers/pci/pci.h memory/paging.h drivers/log.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/keyboard.o: drivers/keyboard.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/idt.o: interrupts/idt.asm
	mkdir -p $(BUILD)
	$(NASM) -f elf32 interrupts/idt.asm -o build/idt.o

$(BUILD)/isr.o: interrupts/isr.asm
	mkdir -p $(BUILD)
	$(NASM) -f elf32 interrupts/isr.asm -o build/isr.o

$(BUILD)/idt_c.o: interrupts/idt_c.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/pic.o: interrupts/pic.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/gdt.o: interrupts/gdt.asm
	mkdir -p $(BUILD)
	$(NASM) -f elf32 interrupts/gdt.asm -o build/gdt.o

$(BUILD)/gdt_c.o: interrupts/gdt.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/pmm.o: memory/pmm.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/paging.o: memory/paging.c memory/paging.h memory/cpu.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/heap.o: memory/heap.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/diagnostics.o: kernel/diagnostics.c kernel/diagnostics.h memory/cpu.h memory/paging.h drivers/pci/pci.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

build/cpu.o: memory/cpu.c memory/cpu.h
	$(CC) $(CFLAGS) -c memory/cpu.c -o build/cpu.o

build/cpu_asm.o: memory/cpu.asm
	$(NASM) -f elf32 memory/cpu.asm -o build/cpu_asm.o

$(BUILD)/log.o: drivers/log.c drivers/log.h drivers/console.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/mission_display.o: mission/mission_display.c mission/mission_display.h drivers/framebuffer.h drivers/font.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/dashboard.o: kernel/dashboard.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/pit.o: interrupts/pit.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/scheduler.o: kernel/scheduler.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/task_manager.o: tasks/task_manager.c tasks/task_manager.h kernel/scheduler.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/dashboard_task.o: tasks/dashboard.c tasks/tasks.h tasks/task_manager.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/tasks.o: tasks/tasks.c tasks/tasks.h tasks/task_manager.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(KERNEL): $(BUILD)/boot.o $(BUILD)/kernel.o $(BUILD)/vga.o $(BUILD)/port.o $(BUILD)/keyboard.o $(BUILD)/idt.o $(BUILD)/idt_c.o $(BUILD)/isr.o $(BUILD)/pic.o $(BUILD)/gdt.o $(BUILD)/gdt_c.o $(BUILD)/pit.o $(BUILD)/scheduler.o linker.ld $(BUILD)/framebuffer.o $(BUILD)/font.o $(BUILD)/console.o $(BUILD)/terminal.o $(BUILD)/shell.o $(BUILD)/i8042.o $(BUILD)/pmm.o $(BUILD)/dashboard.o $(BUILD)/paging.o $(BUILD)/cpu_asm.o $(BUILD)/cpu.o $(BUILD)/log.o $(BUILD)/diagnostics.o $(BUILD)/heap.o $(BUILD)/task_manager.o $(BUILD)/dashboard_task.o $(BUILD)/tasks.o $(BUILD)/mission_display.o $(BUILD)/pci.o $(BUILD)/intel_backlight.o
	$(LD) -T linker.ld -o $@ $(BUILD)/boot.o $(BUILD)/kernel.o $(BUILD)/vga.o $(BUILD)/port.o $(BUILD)/keyboard.o $(BUILD)/isr.o $(BUILD)/idt.o $(BUILD)/idt_c.o $(BUILD)/pic.o $(BUILD)/gdt.o $(BUILD)/gdt_c.o $(BUILD)/pit.o $(BUILD)/scheduler.o $(BUILD)/framebuffer.o $(BUILD)/font.o $(BUILD)/console.o $(BUILD)/terminal.o $(BUILD)/shell.o $(BUILD)/i8042.o $(BUILD)/pmm.o $(BUILD)/dashboard.o $(BUILD)/paging.o $(BUILD)/cpu_asm.o $(BUILD)/cpu.o $(BUILD)/log.o $(BUILD)/diagnostics.o $(BUILD)/heap.o $(BUILD)/task_manager.o $(BUILD)/dashboard_task.o $(BUILD)/tasks.o $(BUILD)/mission_display.o $(BUILD)/pci.o $(BUILD)/intel_backlight.o

$(ISO): $(KERNEL) grub/grub.cfg
	mkdir -p $(BUILD)/isodir/boot/grub
	cp $(KERNEL) $(BUILD)/isodir/boot/kernel.elf
	cp grub/grub.cfg $(BUILD)/isodir/boot/grub/grub.cfg
	grub-mkrescue -o $@ $(BUILD)/isodir

clean:
	rm -rf $(BUILD)

run: $(ISO)
	qemu-system-i386 -cdrom $(ISO)

.PHONY: all clean run
