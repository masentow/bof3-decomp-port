//! `difftest BEFORE.bin [AFTER.bin]`: runs the retail MIPS of the function the port captured
//! (`bof3 --diff NAME`) in psx-machine from the same RAM, scratchpad and arguments, then prints
//! whether it returned, its v0, and every RAM range where it differs from the port's result.

use std::fs;

const RAM_BASE: u32 = 0x8000_0000;
const RAM_SIZE: usize = 0x20_0000;
const SCRATCHPAD: u32 = 0x1F80_0000;
const SCRATCHPAD_SIZE: usize = 0x400;
const STACK_TOP: u32 = 0x801F_FF00; // the port leaves the retail stack unused
const STACK_SLACK: u32 = 0x1_0000; // stack bytes the MIPS run may write, not compared
const RETURN: u32 = 0x8000_0F00; // a return address no game code uses
const BUDGET: u64 = 200_000_000;
const MAX_RANGES: usize = 40;

struct Snapshot {
    address: u32,
    args: [u32; 4],
    result: u32,
    ram: Vec<u8>,
    scratchpad: Vec<u8>,
}

fn read(path: &str) -> Result<Snapshot, Box<dyn std::error::Error>> {
    let bytes = fs::read(path)?;
    if bytes.get(..8) != Some(b"BOF3DIFF".as_slice()) {
        return Err(format!("{path}: not a bof3 diff snapshot").into());
    }
    let word = |i: usize| u32::from_le_bytes(bytes[8 + 4 * i..12 + 4 * i].try_into().unwrap());
    let body = 8 + 4 * 7;
    Ok(Snapshot {
        address: word(1),
        args: [word(2), word(3), word(4), word(5)],
        result: word(6),
        ram: bytes[body..body + RAM_SIZE].to_vec(),
        scratchpad: bytes[body + RAM_SIZE..body + RAM_SIZE + SCRATCHPAD_SIZE].to_vec(),
    })
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let args: Vec<String> = std::env::args().collect();
    if args.len() < 2 {
        eprintln!("usage: difftest BEFORE.bin [AFTER.bin]");
        std::process::exit(2);
    }
    let before = read(&args[1])?;
    let mut machine = psx_machine::Machine::with_kernel();
    machine.write_ram(RAM_BASE, &before.ram);
    for (i, byte) in before.scratchpad.iter().enumerate() {
        machine.bus_mut().write8(SCRATCHPAD + i as u32, *byte);
    }
    let cpu = machine.cpu_mut();
    for (i, arg) in before.args.iter().enumerate() {
        cpu.set_reg(4 + i, *arg);
    }
    cpu.set_reg(29, STACK_TOP);
    cpu.set_reg(31, RETURN);
    cpu.set_pc(before.address);

    let stop = machine
        .run_until_pc(RETURN, BUDGET)
        .map_err(|halt| format!("halted: {halt}"))?;
    let returned = matches!(stop, psx_machine::Stop::Pc);
    let v0 = machine.cpu().reg(2);
    println!(
        "function 0x{:08X} args {:08X?}: MIPS {} after {} instructions, v0 0x{v0:08X}",
        before.address,
        before.args,
        if returned {
            "returned"
        } else {
            "did not return"
        },
        machine.instructions(),
    );
    if !returned {
        println!("  pc 0x{:08X}", machine.cpu().pc());
        return Ok(());
    }

    let Some(after_path) = args.get(2) else {
        return Ok(());
    };
    let after = read(after_path)?;
    println!(
        "  native result 0x{:08X}{}",
        after.result,
        if after.result == v0 {
            ""
        } else {
            "  <- differs"
        }
    );
    let ram = machine.ram();
    let stack_low = (STACK_TOP - STACK_SLACK - RAM_BASE) as usize;
    let mut ranges = Vec::new();
    let mut i = 0;
    while i < RAM_SIZE {
        if ram[i] != after.ram[i] && !(stack_low..RAM_SIZE).contains(&i) {
            let start = i;
            while i < RAM_SIZE && ram[i] != after.ram[i] {
                i += 1;
            }
            ranges.push((start, i));
        }
        i += 1;
    }
    println!("  RAM: {} differing ranges (MIPS vs native)", ranges.len());
    for &(start, end) in ranges.iter().take(MAX_RANGES) {
        let shown = (end - start).min(16);
        println!(
            "    0x{:08X}+{}: {:02X?} vs {:02X?}",
            RAM_BASE as usize + start,
            end - start,
            &ram[start..start + shown],
            &after.ram[start..start + shown]
        );
    }
    Ok(())
}
