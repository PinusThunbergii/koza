"""Exercise the actual digital burst image with a synthetic DMA and timer."""
from math import sin, pi
from struct import unpack
from unicorn import UC_HOOK_MEM_READ
from bridge import (Board, ROOT, RAM, CODEC, TIMER, DMA, TX, ENGINE, OFF, TC, ERROR,
                    ENABLED, CONFIG, SOURCE, DEST, LINK, CONTROL, STOP, UC_ARM_REG_SP,
                    UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0)


class Burst(Board):
    def __init__(self, fault):
        super().__init__((bytes(0x6000)+(ROOT/'build/arm/dma_burst.bin').read_bytes(), {}))
        self.fault = fault
        self.frames = bytearray()
        self.ticks = 0
        self.cpu.hook_add(UC_HOOK_MEM_READ, self.tick, begin=TIMER, end=TIMER+3)

    def write(self, cpu, access, address, size, value, data):
        assert address in {CODEC,CODEC+4,CODEC+48,ENGINE,CONFIG,SOURCE,DEST,LINK,CONTROL,DMA+8,DMA+16}
        if address == CODEC:
            assert value in (0,0x21,0x29)
        super().write(cpu,access,address,size,value,data)

    def tick(self, cpu, access, address, size, value, data):
        self.put(TIMER,self.get(TIMER)-1)
        if self.get(CODEC)!=0x29:
            return
        self.ticks += 1
        if self.get(CONFIG)!=0x841:
            self.put(TX,16)
            return
        if self.ticks % 16 or self.fault=='timeout':
            return
        i=len(self.frames)//192
        if i==10 and self.fault=='error':
            self.put(ERROR,1)
            return
        assert self.get(ENGINE)==OFF+1 and self.get(DEST)==CODEC+28
        assert self.get(CONTROL)==0x84240060-(4 if not i else 0)
        src=self.get(SOURCE)
        assert src==0x20007174+200*(i%2)
        block=cpu.mem_read(src,192)
        edge=min(i,127-i)
        scale=min(16,max(0,edge-7))
        for j,(left,right) in enumerate(zip(*[iter(unpack('<96h',block))]*2)):
            assert left==int(round(128*sin(j*pi/24))*scale/16) and right==0,(i,j,left)
        self.frames.extend(block)
        link=self.get(LINK)
        assert link==(0x20006980+16*i if i<127 else 0)
        if link:
            for reg,val in zip((SOURCE,DEST,LINK,CONTROL),unpack('<4I',cpu.mem_read(link,16))):
                self.put(reg,val)
        else:
            self.put(SOURCE,src+190)
            self.put(CONTROL,0x84240000)
            self.put(CONFIG,0x840)
            self.put(ENABLED,0xc0)
        self.put(TC,1)

    def execute(self):
        if self.fault=='busy':
            self.put(CODEC+144,1)
        cpu=self.cpu
        cpu.reg_write(UC_ARM_REG_SP,STOP)
        cpu.reg_write(UC_ARM_REG_LR,STOP|1)
        cpu.emu_start(RAM+0x6001,STOP,count=2500000)
        assert cpu.reg_read(UC_ARM_REG_PC)==STOP
        rc=cpu.reg_read(UC_ARM_REG_R0)
        assert rc=={'ok':0x4b425253,'busy':1,'error':6,'timeout':6}[self.fault],hex(rc)
        assert len(self.frames)==192*{'ok':128,'busy':0,'error':10,'timeout':0}[self.fault]
        for reg,val in self.initial.items():
            assert self.get(reg)==val
        assert not any(self.get(a) for a in (CODEC,TC,ERROR,CONFIG,SOURCE,DEST,LINK,CONTROL))
        print('PASS',self.fault,len(self.frames)//4,'frames')
        return self.frames


if __name__=='__main__':
    if not __debug__:
        raise SystemExit('Assertions required')
    for case in ('ok','busy','error','timeout'):
        Burst(case).execute()
