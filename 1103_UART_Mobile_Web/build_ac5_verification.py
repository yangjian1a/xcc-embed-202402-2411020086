from pathlib import Path
import subprocess, xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parent
def build():
    # Build with the compiler actually installed and licensed, preserving the AC6 project.
    out=ROOT/'MDK-ARM/Build_AC5_Verification';out.mkdir(exist_ok=True)
    includes=['Core/Inc','Drivers/STM32F4xx_HAL_Driver/Inc','Drivers/STM32F4xx_HAL_Driver/Inc/Legacy','Drivers/CMSIS/Device/ST/STM32F4xx/Include','Drivers/CMSIS/Include']
    tools=Path(r'D:\Mdk5\ARM\ARMCC\bin');log=[];objects=[]
    doc=ET.parse(ROOT/'MDK-ARM/UART_TIME_TH.uvprojx')
    def run(cmd):
        result=subprocess.run(list(map(str,cmd)),cwd=ROOT/'MDK-ARM',capture_output=True,text=True,errors='replace');log.append(' '.join(map(str,cmd))+'\n'+result.stdout+result.stderr)
        if result.returncode:
            (ROOT/'evidence/build_ac5_verification.log').write_text('\n'.join(log),encoding='utf-8');print((result.stdout+result.stderr)[-4000:]);raise SystemExit(result.returncode)
    for f in doc.findall('.//Group/Files/File'):
        src=(ROOT/'MDK-ARM'/f.findtext('FilePath').replace('\\','/')).resolve()
        if src.suffix not in ['.c','.s']:continue
        obj=out/(src.stem+'.o');objects.append(obj)
        if src.suffix=='.s':cmd=[tools/'armasm.exe','--cpu','Cortex-M4.fp','--pd','__MICROLIB SETA 1','-o',obj,src]
        else:cmd=[tools/'armcc.exe','--cpu','Cortex-M4.fp','--c99','--library_type=microlib','-O1','--apcs=interwork','--split_sections','-DUSE_HAL_DRIVER','-DSTM32F407xx',*[f'-I{ROOT/p}' for p in includes],'-c',src,'-o',obj]
        run(cmd)
    scatter=out/'lab.sct';scatter.write_text('LR_IROM1 0x08000000 0x80000 {\n ER_IROM1 0x08000000 0x80000 {\n *.o (RESET, +First)\n *(InRoot$$Sections)\n .ANY (+RO)\n }\n RW_IRAM1 0x20000000 0x20000 { .ANY (+RW +ZI) }\n}\n',encoding='ascii')
    run([tools/'armlink.exe','--cpu','Cortex-M4.fp','--library_type=microlib','--strict','--scatter',scatter,'--map','--list',out/'UART_TIME_TH.map','--info=sizes','-o',out/'UART_TIME_TH.axf',*objects])
    run([tools/'fromelf.exe','--i32combined','--output',out/'UART_TIME_TH.hex',out/'UART_TIME_TH.axf'])
    (ROOT/'evidence/build_ac5_verification.log').write_text('\n'.join(log),encoding='utf-8');print('AC5 verification AXF/HEX built. This is NOT an AC6 build.')

if __name__=="__main__":build()
