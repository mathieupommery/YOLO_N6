const fs=require('fs'),p=require('path'),cp=require('child_process');
const root=p.resolve(__dirname,'..'),proj=p.join(root,'FSBL'),out=p.join(proj,'WebcamDebug');fs.mkdirSync(out,{recursive:true});
const fix=cp.spawnSync('powershell.exe',['-NoProfile','-ExecutionPolicy','Bypass','-File',p.join(root,'tools','AfterGenerate.ps1'),'-SoftwareRoot',root],{encoding:'utf8'});if(fix.status!==0)throw Error(fix.stdout+fix.stderr);
const gcc=process.argv[2] || 'arm-none-eabi-gcc';
const walk=dir=>fs.readdirSync(dir,{withFileTypes:true}).flatMap(x=>x.isDirectory()?walk(p.join(dir,x.name)):[p.join(dir,x.name)]);
const xml=fs.readFileSync(p.join(proj,'.project'),'utf8');
const linked=[...xml.matchAll(/<locationURI>([^<]+)<\/locationURI>/g)].map(m=>m[1]).filter(x=>x.endsWith('.c')).map(x=>x.replace('PARENT-1-PROJECT_LOC',root));
const files=[...new Set([...linked,...walk(p.join(proj,'Core')).filter(x=>/\.(c|s)$/i.test(x)),...walk(p.join(proj,'USBX')).filter(x=>x.endsWith('.c'))])];
const inc=['FSBL/Core/Inc','Drivers/STM32N6xx_HAL_Driver/Inc','Drivers/STM32N6xx_HAL_Driver/Inc/Legacy','Drivers/CMSIS/Device/ST/STM32N6xx/Include','Drivers/CMSIS/Include','FSBL/USBX/App','FSBL/USBX/Target',
 'Middlewares/ST/usbx/common/core/inc','Middlewares/ST/usbx/common/usbx_device_classes/inc','Middlewares/ST/usbx/common/usbx_stm32_device_controllers','Middlewares/ST/usbx/ports/generic/inc',
 ...['','boot','sal','nor_sfdp','psram','sdcard','user'].map(x=>'Middlewares/ST/STM32_ExtMem_Manager/'+x)].map(x=>'-I'+p.join(root,x));
const common=['-mcpu=cortex-m55','-mthumb','-mfpu=fpv5-d16','-mfloat-abi=hard','-mcmse','-g3','-O1','-ffunction-sections','-fdata-sections','-Wall','-Wextra','-DUSE_HAL_DRIVER','-DSTM32N657xx','-DUX_INCLUDE_USER_DEFINE_FILE','--specs=nano.specs'];
let log='',objects=[];
for(let i=0;i<files.length;i++){
 const src=files[i],obj=p.join(out,i+'_'+p.basename(src)+'.o');objects.push(obj);

 const res=cp.spawnSync(gcc,[...common,...inc,...(/\.s$/i.test(src)?['-x','assembler-with-cpp']:['-std=gnu11']),'-c',src,'-o',obj],{encoding:'utf8'});
 log+=(res.stdout||'')+(res.stderr||'');
 if(res.error || res.status!==0){log+=String(res.error||'');fs.writeFileSync(p.join(out,'build.log'),log);console.log(log);process.exit(1);}
}
fs.writeFileSync(p.join(out,'objects.rsp'),objects.map(x=>'"'+x.replaceAll('\\','/')+'"').join('\n'));
const elf=p.join(out,'SOFTWARE_FSBL_WEBCAM.elf');
const res=cp.spawnSync(gcc,[...common,'@'+p.join(out,'objects.rsp'),'-T'+p.join(proj,'webcam_ram.ld'),'--specs=nosys.specs','-Wl,--gc-sections','-Wl,-Map='+p.join(out,'SOFTWARE_FSBL_WEBCAM.map'),'-Wl,--print-memory-usage','-Wl,--start-group','-lc','-lm','-Wl,--end-group','-o',elf],{encoding:'utf8'});
log+=(res.stdout||'')+(res.stderr||'');if(res.error)log+=String(res.error);fs.writeFileSync(p.join(out,'build.log'),log);console.log(log);console.log('Compiled sources:',files.length);process.exit(res.error?1:res.status);
