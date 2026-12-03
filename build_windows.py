"""Build a 64-bit Windows GUI executable with the locally installed GCC, LLVM and PE linker."""
from pathlib import Path
import ctypes as ct
import os, re, subprocess, struct, zipfile
from PIL import Image, ImageDraw
from io import BytesIO

root = Path(__file__).resolve().parent
out = root / "build"
src = root / "native"
out.mkdir(exist_ok=True)
target = b"x86_64-pc-windows-gnu"
llvm = ct.CDLL("libLLVM.so.19.1")
P, S, I, Z = ct.c_void_p, ct.c_char_p, ct.c_int, ct.c_size_t
def api(name, result, *args):
    func = getattr(llvm, name)
    func.argtypes, func.restype = args, result
    return func
for part in ["TargetInfo","Target","TargetMC","AsmPrinter","AsmParser"]:
    api("LLVMInitializeX86"+part, None)()
t, msg = P(), S()
assert not api("LLVMGetTargetFromTriple",I,S,ct.POINTER(P),ct.POINTER(S))(target,ct.byref(t),ct.byref(msg))
tm = api("LLVMCreateTargetMachine",P,P,S,S,S,I,I,I)(t,target,b"x86-64",b"",2,0,0)
def assemble(name, asm):
    module = api("LLVMModuleCreateWithName",P,S)(name.encode())
    api("LLVMSetTarget",None,P,S)(module,target)
    code = asm.encode()
    api("LLVMSetModuleInlineAsm2",None,P,S,Z)(module,code,len(code))
    obj = out / (name+".obj")
    if api("LLVMTargetMachineEmitToFile",I,P,P,S,I,ct.POINTER(S))(tm,module,os.fsencode(obj),1,ct.byref(msg)):
        raise RuntimeError(msg.value.decode())
    api("LLVMDisposeModule",None,P)(module)
    return obj

def win_assembly(raw):
    lines, proc, prolog = [], None, False
    for line in raw.splitlines():
        s=line.strip()
        if s.startswith((".file", ".ident", ".size", ".hidden", ".local", ".addrsig")):
            continue
        if s.startswith(".type"):
            if "@function" in s: proc = s[5:].split(",")[0].strip()
            continue
        if s.startswith(".comm"):
            symbol,size,alignment = s.split(None,1)[1].split(",")
            lines.extend(['.pushsection .bss,"bw"', '.balign '+alignment, symbol+':', '.space '+size, '.popsection'])
            continue
        if s.startswith(".section"):
            section=s.split()[1].split(",")[0]
            if section.startswith(".note") or section.startswith(".comment"): continue
            if section.startswith((".rodata",".data.rel.ro")): line='\t.section .rdata,"dr"'
            elif section.startswith(".text"): line="\t.text"
            elif section.startswith(".data"): line="\t.data"
            else: raise ValueError(s)
        if proc and s==proc+":":
            lines.extend([".seh_proc "+proc,line])
            prolog=True
            continue
        if s==".cfi_endproc":
            if prolog: lines.append(".seh_endprologue")
            lines.append(".seh_endproc")
            proc=None; prolog=False
            continue
        if s.startswith(".cfi_"): continue
        if prolog and s and not s.startswith((".", "#")) and not s.endswith(":"):
            match=re.fullmatch(r"pushq\s+%(rbx|rdi|rsi|rbp|r1[2-5])",s)
            sub=re.fullmatch(r"subq\s+\$(\d+),\s*%rsp",s)
            if match:
                lines.extend([line,".seh_pushreg "+match[1]]); continue
            if sub:
                lines.extend([line,".seh_stackalloc "+sub[1]]); continue
            # GCC sometimes interleaves register moves with saves in the prologue.
            # The CFI description below anchors each change in stack depth.
        lines.append(line.replace("@PLT",""))
    return "\n".join(lines)+"\n"

def convert_asm(raw):
    # Resolve the end of each real prologue from the first sequence of increasing CFI offsets.
    result=win_assembly(raw).splitlines()
    start=0
    while start<len(result):
        if not result[start].startswith(".seh_proc "): start+=1; continue
        end=result.index(".seh_endproc",start)
        seq=result[start:end]
        if ".seh_endprologue" in seq: seq.remove(".seh_endprologue")
        # All functions use a fixed outgoing argument frame. Suppress any duplicate
        # unwind operations GCC would emit in a secondary/merged epilogue path.
        anchor=2
        for n,line in enumerate(seq):
            if line.startswith((".seh_pushreg ",".seh_stackalloc ")): anchor=n+1
        seq.insert(anchor,".seh_endprologue")
        result[start:end]=seq
        start=start+len(seq)+1
    return "\n".join(result)+"\n"

def run(args):
    subprocess.run([str(x) for x in args],check=True)

def import_libraries():
    libs=[]
    for dll, names in groups.items():
        defs=out/(dll+".def")
        defs.write_text("LIBRARY "+dll+".dll\nEXPORTS\n"+"\n".join(names)+"\n")
        # Build import libraries only. Windows supplies the system DLLs at runtime.
        syms=assemble(dll+"-exports",".text\n"+"\n".join(".globl "+n+"\n"+n+":\nret" for n in names))
        lib=out/("lib"+dll+".a")
        run(["ld","-mi386pep","--dll","--no-insert-timestamp","--entry","0","--out-implib",lib,"-o",out/(dll+".dll"),defs,syms])
        libs.append(lib)
    return libs

def resources():
    manifest='''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
<assemblyIdentity version="2.0.0.0" processorArchitecture="amd64" name="BookNook.Reader" type="win32"/>
<description>Book Nook desktop reader</description>
<dependency><dependentAssembly><assemblyIdentity type="win32" name="Microsoft.Windows.Common-Controls" version="6.0.0.0" processorArchitecture="*" publicKeyToken="6595b64144ccf1df" language="*"/></dependentAssembly></dependency>
<trustInfo xmlns="urn:schemas-microsoft-com:asm.v3"><security><requestedPrivileges><requestedExecutionLevel level="asInvoker" uiAccess="false"/></requestedPrivileges></security></trustInfo>
<application xmlns="urn:schemas-microsoft-com:asm.v3"><windowsSettings><dpiAware xmlns="http://schemas.microsoft.com/SMI/2005/WindowsSettings">true/pm</dpiAware><dpiAwareness xmlns="http://schemas.microsoft.com/SMI/2016/WindowsSettings">PerMonitorV2,PerMonitor</dpiAwareness></windowsSettings></application>
<compatibility xmlns="urn:schemas-microsoft-com:compatibility.v1"><application><supportedOS Id="{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}"/></application></compatibility></assembly>'''
    image=Image.new("RGBA",(256,256))
    d=ImageDraw.Draw(image)
    d.rounded_rectangle((5,5,251,251),radius=53,fill="#244e45")
    d.polygon([(40,69),(75,63),(105,67),(128,81),(128,193),(105,180),(72,174),(40,179)],fill="#fff4de")
    d.polygon([(134,81),(154,69),(186,63),(215,68),(215,178),(186,174),(155,181),(134,193)],fill="#e0c59b")
    d.polygon([(173,66),(187,64),(187,112),(180,106),(173,115)],fill="#bc7149")
    image.save(out/"BookNook.ico", sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])
    files={}; group=struct.pack("<HHH",0,1,4)
    for i,size in enumerate([16,32,48,256],1):
        small=image.resize((size,size),Image.Resampling.LANCZOS); b=BytesIO();small.save(b,"PNG");data=b.getvalue()
        files[(3,i)]=data;group+=struct.pack("<BBBBHHIH",size%256,size%256,0,0,1,32,len(data),i)
    files[(14,1)],files[(24,1)]=group,manifest.encode()
    source_buffer=BytesIO()
    with zipfile.ZipFile(source_buffer,"w",zipfile.ZIP_DEFLATED) as source_archive:
        for path in [root/"build_windows.py", *sorted(src.glob("*"))]:
            if path.is_file(): source_archive.write(path,path.relative_to(root))
    files[(10,201)]=source_buffer.getvalue()
    tree={}
    for (kind,item),data in files.items(): tree.setdefault(kind,{})[item]={1033:data}
    asm=['.section .rsrc,"dr"','root:']
    def directory(label, obj):
        if label!='root': asm.append(label+':')
        asm.extend(['.long 0,0','.short 0,0,0,'+str(len(obj))])
        for k,v in sorted(obj.items()):
            child=label+"_"+str(k)
            asm.append('.long '+str(k)+','+child+'-root'+('+0x80000000' if isinstance(v,dict) else ''))
        for k,v in sorted(obj.items()):
            child=label+'_'+str(k)
            if isinstance(v,dict): directory(child,v)
            else:
                path=out/(child+'.bin');path.write_bytes(v)
                asm.extend([child+':','.rva '+child+'_bytes','.long '+str(len(v))+',0,0','.balign 4',child+'_bytes:','.incbin "'+str(path)+'"','.balign 4'])
    directory('root',tree)
    return assemble("booknook-resources","\n".join(asm)+"\n")

groups={}
for line in (src/"imports.txt").read_text().splitlines():
    if line.strip():
        dll,syms=line.split(":");groups[dll]=syms.split()

objects=[]
for unit in sorted(src.glob("*.c")):
    asm=out/(unit.stem+".s")
    args=["gcc","-S","-std=c11","-Os","-Wall","-Wextra","-Werror=implicit-function-declaration","-Werror=incompatible-pointer-types",
          "-mabi=ms","-mno-red-zone","-maccumulate-outgoing-args","-fshort-wchar","-fpie","-fvisibility=hidden","-ffreestanding",
          "-fno-stack-protector","-fno-common","-fasynchronous-unwind-tables","-fno-shrink-wrap","-fno-shrink-wrap-separate",
          "-fno-reorder-blocks-and-partition","-fno-jump-tables","-fomit-frame-pointer",
          "-mcmodel=small","-I",src]
    args += ["-ffixed-xmm"+str(i) for i in range(6,16)]
    run(args+[unit,"-o",asm])
    objects.append(assemble(unit.stem,convert_asm(asm.read_text())))
libs=import_libraries()
run(["ld","-mi386pep","--no-insert-timestamp","--subsystem","windows:6.2","--entry","book_nook_start","--dynamicbase",
     "--nxcompat","--high-entropy-va","--enable-reloc-section","--image-base","0x400000","--stack","4194304","--strip-all",
     "-o",out/"BookNook.exe",*objects,resources(),*libs])
print(out/"BookNook.exe")
