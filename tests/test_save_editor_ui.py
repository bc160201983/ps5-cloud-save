"""Run the embedded save-file editor with synthetic copies. No dashboard is contacted."""
import base64
from pathlib import Path
import shutil
import struct
import subprocess
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
NODE = shutil.which("node")

HARNESS = r"""
const assert = require('node:assert/strict');
const fs = require('node:fs'), vm = require('node:vm');
const html = fs.readFileSync('ps5/ui.html', 'utf8');
const start = html.indexOf('const SaveLab='), end = html.indexOf('const lab={', start);
assert(start >= 0 && end > start);
const ctx = {TextEncoder, TextDecoder, DataView, Uint8Array, Uint32Array, URLSearchParams};
vm.runInNewContext(html.slice(start, end) + ';this.S=SaveLab;this.D=SaveDraft;this.C=SaveCheats;this.L=CheatLibrary;', ctx);
const {S, D, C, L} = ctx;
function copy(value=1250, start=8, size=256) {
  const bytes = new Uint8Array(start+size+20).subarray(13);
  new DataView(bytes.buffer,bytes.byteOffset).setInt32(start+60,value,true);
  return {bytes,title:'PPSA00001',version:'01.000.002',
    slots:[{index:0,slot:'Manual01',files:[{name:'progress.bin',start,size}]}]};
}
function wallet(value=1250,start=8,size=256) {
  const a=copy(value,start,size);
  a.bytes.set(new TextEncoder().encode('PlayerWallet'),start+37);
  a.bytes.set(new TextEncoder().encode('Credits'),start+52);
  return a;
}
function collect(it) {
  let prev = -1;
  for(;;) {
    const step=it.next();
    if(step.done)return step.value;
    assert(step.value>=prev && step.value<=1);
    prev=step.value;
  }
}
function at(off=60,type='int32') {
  return {slot:'Manual01',file:'progress.bin',type,off,abs:0};
}
"""


@unittest.skipUnless(NODE, "Node.js is required to exercise the dashboard JavaScript")
class SaveEditorTests(unittest.TestCase):
    def run_editor(self, body):
        subprocess.run([NODE, "-e", HARNESS + body], check=True, cwd=ROOT, timeout=20)

    def test_narrow_by_slot_file_and_relative_position(self):
        self.run_editor(r"""
const a=copy(), b=copy(1490,32);
const first=S.find(a,1250,['int32']);
assert.equal(first.length,1);
const original=S.read(a,first[0]);
assert.equal(original,1250);
const next=collect(S.search(b,{value:1490,types:['int32'],slot:'Manual01',before:a,prior:first}));
assert.equal(next.length,1);
assert.equal(next[0].previous,1250);
assert.equal(next[0].abs,32+60);
assert.equal(S.read(b,next[0]),1490);
assert.equal(S.changed(a,b,'increased',['int32'],first).length,1);
assert.equal(S.changed(a,b,'decreased',['int32'],first).length,0);
assert.equal(S.changed(a,b,'unchanged',['int32'],first).length,0);
assert.equal(S.changed(b,a,'decreased',['int32']).length,1);
assert.equal(S.changed(a,a,'unchanged',['int32'],first).length,1);
assert.equal(collect(S.search(b,{value:1490,types:['int32'],slot:'Other'})).length,0);
assert.equal(S.changed(a,copy(1490,4,257),'changed',['int32']).length,0);
b.slots[0].files[0].name='different.bin';
assert.equal(S.changed(a,b,'changed',['int32']).length,0);
assert.throws(()=>S.changed(a,{...b,version:'02'},'changed',['int32']),/version/);
assert.throws(()=>S.changed(a,{...b,title:'PPSA00002'},'changed',['int32']),/version/);
""")

    def test_exact_and_rounded_decimals_are_different(self):
        self.run_editor(r"""
const a=copy(), v=new DataView(a.bytes.buffer,a.bytes.byteOffset);
v.setFloat32(8+25,7.34,true);
v.setFloat64(8+100,7.005,true);
const types=['float','double'];
assert.equal(S.find(a,7,types).length,0);
assert(S.find(a,7.34,['float']).some(r=>r.off===25));
assert(S.find(a,7.005,['double']).some(r=>r.off===100));
const rounded=collect(S.search(a,{value:7,types,rounded:true}));
assert(rounded.some(r=>r.off===25 && r.type==='float'));
assert(rounded.some(r=>r.off===100 && r.type==='double'));
assert.throws(()=>S.find(a,Infinity,types),/finite/);
assert.throws(()=>S.find(a,23,['bogus']),/number type/);
""")

    def test_large_scans_yield_and_respect_the_match_limit(self):
        self.run_editor(r"""
const a=copy(0,0,524288);
const it=S.search(a,{value:77,types:['uint8']});
assert.equal(it.next().value,0);
assert(it.next().value>0);
assert(it.return().done);
assert.equal(S.find(a,0,['uint8']).length,5000);
assert.equal(collect(S.search(a,{value:0,types:['uint8'],limit:5001})).length,5001);
assert.equal(collect(S.search(a,{value:77,types:['uint8','int32']})).length,0);
""")

    def test_draft_arithmetic_is_atomic_and_recalculates_offsets(self):
        self.run_editor(r"""
const a=copy(), original=a.bytes.slice();
const set=D.plan(a,[],[at()],'set',1700);
assert.equal(set[0].abs,68);
assert.equal(set[0].before,1250);
assert.equal(set[0].value,1700);
const plus=D.plan(a,set,[at()],'add',25);
assert.equal(plus.length,1);
assert.equal(plus[0].value,1275);
assert.equal(set[0].value,1700);
assert.equal(D.plan(a,[],[at()],'subtract',50)[0].value,1200);
assert.equal(D.plan(a,set,[at(64,'uint8')],'set',255).length,2);
assert.throws(()=>D.plan(a,set,[at(64),at(61,'int16')],'set',100),/overlap/);
assert.throws(()=>D.plan(a,set,[at(60),at(60)],'set',1),/same field/);
assert.throws(()=>D.plan(a,set,[at()],'add',0),/already/);
assert.throws(()=>D.plan(a,set,[at(91,'uint8')],'set',-1),/range/);
assert.throws(()=>D.plan(a,set,[at(64,'float')],'set',1e-50),/too small/);
assert.throws(()=>D.plan(a,set,[at()],'set',2147483648),/range/);
assert.throws(()=>D.plan(a,set,[at()],'set',1.5),/range/);
assert.throws(()=>D.plan(a,set,[at(253)],'set',42),/no longer fits/);
assert.throws(()=>D.plan(a,set,[at(-1)],'set',42),/no longer fits/);
assert.throws(()=>D.plan(a,set,[],'set',2),/Select a match/);
assert.equal(set.length,1);
assert.deepEqual(a.bytes,original);
""")

    def test_mismatched_or_ambiguous_copies_are_rejected(self):
        self.run_editor(r"""
const a=copy(), first=a.slots[0];
D.validateCopy(a,a.title);
assert.throws(()=>D.validateCopy(a,'PPSA00002'),/game/);
for(const slot of [{...first,index:1},{...first,slot:'Manual02'}])
  assert.throws(()=>D.validateCopy({...a,slots:[first,slot]},a.title),/ambiguous slots/);
first.files.push({...first.files[0]});
assert.throws(()=>D.validateCopy(a,a.title),/ambiguous files/);
first.files.pop();
first.files[0].size=NaN;
assert.throws(()=>D.validateCopy(a,a.title),/ambiguous files/);
const encrypted=copy(10);
encrypted.bytes.set(new TextEncoder().encode('DSSS'),8);
assert.equal(S.find(encrypted,10,['int32']).length,0);
assert.equal(S.changed(encrypted,copy(),'changed',['int32']).length,0);
assert.throws(()=>D.plan(encrypted,[],[at()],'set',100),/encrypted/);
""")

    def test_confirmation_must_match_the_archive_and_every_slot(self):
        self.run_editor(r"""
const proof={file:'checked.zip',sha256:'a'.repeat(64)};
const status={...proof,ok:true}, pkg=copy();
assert.equal(D.confirmed(status,proof),true);
for(const bad of [{},null,{...status,partial:true},{...status,file:'other.zip'},
                  {...status,ok:false},{...status,sha256:'b'.repeat(64)}])
  assert.equal(D.confirmed(bad,proof),false);
const done={...status,partial:false,written:['Manual01'],skipped:[],failed:[]};
assert(D.replaced(done,proof,pkg));
for(const bad of [status,{...done,partial:true},{...done,written:[]},{...done,written:['Auto']},
                  {...done,skipped:['Auto']},{...done,failed:['Auto']},{...done,written:['Manual01','Manual01']}])
  assert.equal(D.replaced(bad,proof,pkg),false);
pkg.slots.push({slot:'Auto'});
assert.equal(D.replaced(done,proof,pkg),false);
assert.equal(D.replaced({...done,written:['Auto','Manual01']},proof,pkg),true);
""")

    def test_cheat_save_reload_and_relocate_on_a_fresh_copy(self):
        self.run_editor(r"""
const a=wallet(), original=a.bytes.slice();
const draft=D.plan(a,[],[at()],'set',1700);
const fixed=collect(C.capture(a,draft,'  Top up  '));
assert.equal(fixed.name,'Top up');
assert.equal(fixed.format,'PSCLOUD_SAVE_CHEAT_V1');
assert.equal(C.describe(fixed.rules[0]),'Set to 1700');
const plus=collect(C.capture(a,draft,'Bonus','repeat'));
assert.equal(C.describe(plus.rules[0]),'Add 450');
const save=JSON.stringify(C.library([fixed,plus],a.title));
assert(!save.includes('1250'));
const [reload,bonus]=C.library(JSON.parse(save),a.title);
const b=wallet(1490,32);
b.bytes.copyWithin(32+120,32+36,32+96);
b.bytes.fill(0,32+36,32+96);
const next=collect(C.plan(reload,b));
assert.equal(next.added,1);
assert.equal(next.edits[0].before,1490);
assert.equal(next.edits[0].value,1700);
assert.equal(next.edits[0].off,144);
assert.equal(next.edits[0].abs,176);
assert.equal(collect(C.plan(bonus,b)).edits[0].value,1940);
assert.equal(S.read(b,next.edits[0]),1490);
assert.deepEqual(a.bytes,original);
assert.throws(()=>collect(C.plan(fixed,wallet(1700))),/already/);
assert.throws(()=>collect(C.plan(fixed,b,next.edits)),/already in the draft/);
assert.equal(next.edits[0].value,1700);
""")

    def test_cheat_mixed_field_arithmetic_and_whole_draft_rollback(self):
        self.run_editor(r"""
const a=wallet(), extra=at(65,'uint8');
a.bytes[8+65]=50;
const edits=D.plan(a,D.plan(a,[],[at()],'set',1700),[extra],'subtract',10);
const cheat=collect(C.capture(a,edits,'Two fields',['set','repeat']));
assert.equal(C.describe(cheat.rules[1]),'Subtract 10');
const fresh=wallet(900);
fresh.bytes[8+65]=20;
const untouched=D.plan(fresh,[],[at(112,'int16')],'set',100);
const result=collect(C.plan(cheat,fresh,untouched));
assert.equal(result.added,2);
assert.equal(result.edits[1].value,1700);
assert.equal(result.edits[2].value,10);
assert.equal(untouched.length,1);
const other=wallet(1700);
other.bytes[8+65]=40;
const partial=collect(C.plan(cheat,other));
assert.equal(partial.added,1);
assert.equal(partial.skipped,1);
assert.equal(partial.edits[0].value,30);
fresh.bytes[8+65]=2;
assert.throws(()=>collect(C.plan(cheat,fresh,untouched)),/range/);
assert.equal(untouched.length,1);
const overlap=D.plan(a,[],[at(64,'int16')],'set',4);
assert.throws(()=>collect(C.plan(cheat,a,overlap)),/already in the draft/);
assert.equal(overlap.length,1);
const repeated={...cheat,rules:[cheat.rules[0],cheat.rules[0]]};
assert.throws(()=>collect(C.plan(repeated,a)),/overlap/);
""")

    def test_cheat_refuses_incompatible_weak_or_ambiguous_matches(self):
        self.run_editor(r"""
const a=wallet(), d=D.plan(a,[],[at()],'add',50);
assert.throws(()=>collect(C.capture(copy(),d,'Sparse')),/weak/);
assert.throws(()=>collect(C.capture(a,[],'Blank')),/changes/);
assert.throws(()=>collect(C.capture(a,[{...d[0],before:101}],'Stale')),/original/);
const previous=wallet(1210);
previous.bytes[8+39]=7;
const cheat=collect(C.capture(a,d,'Credits','set',previous));
assert.equal(collect(C.plan(cheat,previous)).edits[0].value,1300);
const old=wallet();
old.version='01.001.200';
assert.throws(()=>collect(C.plan(cheat,old)),/version/);
assert.throws(()=>collect(C.plan(cheat,{...a,title:'PPSA22002'})),/game/);
const absent=wallet();
absent.slots[0].slot='Other';
assert.throws(()=>collect(C.plan(cheat,absent)),/missing/);
const changed=wallet();
changed.bytes[8+43]++;
assert.throws(()=>collect(C.plan(cheat,changed)),/not found/);
const encrypted=wallet();
encrypted.bytes.set(new TextEncoder().encode('DSSS'),8);
assert.throws(()=>collect(C.plan(cheat,encrypted)),/encrypted/);
const ambiguous=wallet();
ambiguous.bytes.copyWithin(8+120,8+36,8+96);
assert.throws(()=>collect(C.plan(cheat,ambiguous)),/more than once/);
assert.throws(()=>collect(C.capture(ambiguous,d,'Duplicate')),/more than once/);
const big=wallet(1000,8,400000);
const running=C.plan(cheat,big);
assert.equal(running.next().value,0);
assert(running.next().value>0);
assert(running.return().done);
assert.equal(collect(C.plan(cheat,big)).edits[0].before,1000);
""")

    def test_cheat_library_only_accepts_bounded_numeric_data(self):
        self.run_editor(r"""
const a=wallet(), d=D.plan(a,[],[at()],'set',1700);
const c=collect(C.capture(a,d,'Credits')), r=c.rules[0];
assert.equal(C.library([c],c.title).length,1);
for(const bad of [null,{},[],{...c,format:'PSCLOUD_EDIT_PROFILE_V1'},
   {...c,name:'   '},{...c,name:'foo\nbar'},{...c,name:'a'.repeat(101)},
   {...c,title:[]},{...c,version:'?'},{...c,kind:'live'},
   {...c,script:'alert(1)'},{...c,rules:[]},{...c,rules:Array(65).fill(r)}])
  assert.throws(()=>C.validate(bad));
for(const fields of [{file:'../fake'},{file:'sce_sys/x'},{file:'file//name'},
   {slot:'../bad'},{slot:'Manual/02'},{action:'run'},{amount:NaN},{amount:'12'},
   {amount:2147483648},{amount:-1,action:'add'},{amount:1.5,action:'subtract'},
   {amount:0,action:'subtract'},{type:'int16',amount:65536,action:'add'},
   {type:'float',amount:1e-50},{pattern:'??'},{offset:-1},{chains:[]},{script:'x'}])
  assert.throws(()=>C.validate({...c,rules:[{...r,...fields}]}));
assert.throws(()=>C.library([c,{...c,name:' credits '}],c.title),/already/);
assert.throws(()=>C.library([c],'PPSA00002'),/different game/);
assert.throws(()=>C.library(Array(101).fill(c),c.title),/100/);
const huge=Array.from({length:10},(_,i)=>({...c,name:String(i),rules:Array(64).fill(r)}));
assert.throws(()=>C.library(huge,c.title),/64 KiB/);
""")

    def test_cheat_decimals_respect_precision_and_overflow(self):
        self.run_editor(r"""
const a=wallet(), view=new DataView(a.bytes.buffer,a.bytes.byteOffset);
view.setFloat32(8+60,0.5,true);
const list=D.plan(a,[],[at(60,'float')],'add',0.125);
const c=collect(C.capture(a,list,'Speed','repeat'));
assert.equal(collect(C.plan(c,a)).edits[0].value,0.625);
view.setFloat32(8+60,0.75,true);
assert.equal(collect(C.plan(c,a)).edits[0].value,0.875);
view.setFloat32(8+60,1e20,true);
assert.throws(()=>collect(C.plan(c,a)),/too small/);
view.setFloat32(8+60,Infinity,true);
assert.throws(()=>collect(C.plan(c,a)),/finite/);
view.setFloat64(8+60,50.5,true);
const dec=D.plan(a,[],[at(60,'double')],'subtract',1.75);
const subtract=collect(C.capture(a,dec,'Time','repeat'));
view.setFloat64(8+60,60.75,true);
assert.equal(collect(C.plan(subtract,a)).edits[0].value,59);
const largest=wallet(-2147483648);
const full=D.plan(largest,[],[at()],'set',2147483647);
const plus=collect(C.capture(largest,full,'Max','repeat'));
assert.equal(collect(C.plan(plus,largest)).edits[0].value,2147483647);
assert.throws(()=>collect(C.plan(plus,wallet(0))),/range/);
""")

    def test_cheat_rechecks_multiple_slots_at_block_and_file_boundaries(self):
        self.run_editor(r"""
const a=wallet(1250,8,131300);
const f=a.slots[0].files[0];
const last=f.size-4, v=new DataView(a.bytes.buffer,a.bytes.byteOffset);
const stamp=(off,s)=>a.bytes.set(new TextEncoder().encode(s),8+off);
stamp(last-24,'EndOfSlotStats');v.setInt32(8+last,91,true);
const boundary=65536+23;
stamp(boundary-24,'AcrossTwoChunks');v.setInt32(8+boundary,65,true);
const b=wallet(910,8,256);
const bytes=new Uint8Array(a.bytes.length+b.bytes.length);
bytes.set(a.bytes);bytes.set(b.bytes,a.bytes.length);
a.bytes=bytes;
a.slots.push({index:1,slot:'Manual02',files:[{...b.slots[0].files[0],start:a.bytes.length-b.bytes.length+8}]});
const selected=[at(boundary),at(last),{...at(),slot:'Manual02'}];
const draft=D.plan(a,[],selected,'add',99);
const c=collect(C.capture(a,draft,'All three','repeat'));
const out=collect(C.plan(c,a));
assert.equal(out.added,3);
assert.equal(out.edits[0].value,164);
assert.equal(out.edits[1].value,190);
assert.equal(out.edits[2].value,1009);
assert.equal(out.edits[2].slot,'Manual02');
const short={...a,slots:[a.slots[0]]};
assert.throws(()=>collect(C.plan(c,short)),/missing/);
assert.equal(v.getInt32(8+last,true),91);
""")

    def test_cheat_checksum_bytes_are_excluded_from_reusable_rules(self):
        self.run_editor(r"""
function known(value){
 const a=copy(), v=new DataView(a.bytes.buffer,a.bytes.byteOffset);
 v.setUint32(8,4,true);v.setUint32(12,4,true);
 a.bytes.set(new TextEncoder().encode('HP_DATA_'),8+12);
 v.setInt32(8+20,value,true);
 a.bytes.set(new TextEncoder().encode('PlayerStats'),8+24);
 v.setUint32(8+8,S.crc32(a.bytes,8+12,8+256),true);
 assert(S.formatOf(a,'Manual01','progress.bin'));
 return a;
}
const a=known(91), b=known(51);
const draft=D.plan(a,[],[at(20)],'set',100);
const cheat=collect(C.capture(a,draft,'Health'));
assert.equal(cheat.rules[0].pattern.slice(16,24),'????????');
assert.equal(collect(C.plan(cheat,b)).edits[0].before,51);
const checksum=D.plan(a,[],[at(8)],'set',1);
assert.throws(()=>collect(C.capture(a,checksum,'Bad target')),/checksum/);
const fake={...cheat,rules:[{...cheat.rules[0],offset:8}]};
assert.throws(()=>collect(C.plan(fake,a)),/checksum/);
""")

    def test_cheat_storage_scopes_validates_and_never_replays_writes(self):
        self.run_editor(r"""
const {createHash}=require('node:crypto');
const hash=text=>createHash('sha256').update(text).digest('hex');
const scope={user:'00000001',title:'PPSA00001',other:'ignore'};
let raw='[]',rev=hash(raw),posts=0;
const path='/api/save-cheats?user=00000001&title=PPSA00001';
ctx.api=async route=>{assert.equal(route,path);return {text:raw,revision:rev}};
ctx.fetch=async (route,options)=>{
  posts++;
  assert.equal(options.method,'POST');assert.equal(options.credentials,'same-origin');
  assert.equal(options.headers['X-PSCloud-Request'],'1');
  assert.equal(options.headers['Content-Type'],'application/json');
  if(route!==path+'&revision='+rev)return {ok:false,status:409,json:async()=>({})};
  raw=options.body;rev=hash(raw);
  return {ok:true,status:200,json:async()=>({ok:true})};
};
(async()=>{
  const a=wallet(), c=collect(C.capture(a,D.plan(a,[],[at()],'add',100),'Crédit +100','repeat'));
  const initial=await L.read(scope);
  assert.equal(initial.revision,hash('[]'));
  const stored=await L.write(scope,[c],initial.revision);
  assert.equal(stored.revision,rev);
  assert.equal((await L.read(scope)).items[0].name,c.name);
  assert.equal(posts,1);
  await assert.rejects(L.write(scope,[],initial.revision),/another browser/);
  assert.equal(posts,2);assert.equal(JSON.parse(raw).length,1);
  await assert.rejects(L.write(scope,[{...c,title:'PPSA12345'}],rev),/different game/);
  await assert.rejects(L.write(scope,[],''),/Reload/);
  assert.equal(posts,2);
  ctx.fetch=async()=>{posts++;throw Error('offline')};
  await assert.rejects(L.write(scope,[],rev),/offline/);
  assert.equal(posts,3);
  rev='0'.repeat(64);
  await assert.rejects(L.read(scope),/verified/);
  raw='[{}]';rev=hash(raw);
  await assert.rejects(L.read(scope),/save cheat/);
  assert.equal(posts,3);
})().catch(error=>{console.error(error);process.exitCode=1});
""")

    def test_finished_copy_matches_draft_after_format_repairs(self):
        import test_sharing

        payload = bytearray(128)
        struct.pack_into("<i", payload, 48, 1250)
        file = struct.pack("<III", 4, 4, zlib.crc32(payload)) + payload
        inner = test_sharing.zip_bytes([("progress.bin", file)])
        package = test_sharing.portable(inner=inner, slots=("Manual01",), title="PPSA00001")
        encoded = base64.b64encode(package).decode("ascii")
        self.run_editor(r"""
const a=S.parse(new Uint8Array(Buffer.from('__SAMPLE__','base64')));
D.validateCopy(a,'PPSA00001');
const original=a.bytes.slice();
const draft=D.plan(a,[],[at()],'set',1700);
const out=D.prepare(a,draft);
assert.equal(S.read(out,draft[0]),1700);
assert.equal(S.read(a,draft[0]),1250);
// A change inside the game's checksum would be overwritten during repair.
const overwritten=D.plan(a,[],[at(8)],'set',1700);
assert.throws(()=>D.prepare(a,overwritten),/differs from the draft/);
assert.throws(()=>D.prepare(a,[{...draft[0],before:42}]),/differs from the draft/);
assert.deepEqual(a.bytes,original);
""".replace("__SAMPLE__", encoded))


if __name__ == "__main__":
    unittest.main()
