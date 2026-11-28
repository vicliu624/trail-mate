import test from 'node:test';
import assert from 'node:assert/strict';
import {Identity} from '../../site/node_modules/@reticulum/core/src/index.js';
import {previewReticulumIdentity} from '../../site/device/src/reticulum-identity-import.js';
import {verifyIdentityBackupPayload} from '../../site/device/src/identity-backup-payload.js';
import {authorProofMessage} from '../../site/device/src/author-identity.js';
import {OPERATION} from '../../site/device/src/management-protocol.js';
const operations=[OPERATION.IDENTITY_RESTORE_FORMATS];
async function fixture(){
 const key=crypto.getRandomValues(new Uint8Array(64)),identity=await Identity.fromPrivateKey(key),target=await Identity.generate();
 let generation=7,restoreCount=0,reject=false;
 const publicKey=await target.getPublicKey(),prefix=(await Identity.fullHash(new TextEncoder().encode('lxmf.delivery'))).slice(0,10);
 const delivery=await Identity.truncatedHash(Uint8Array.from([...prefix,...target.identityHash]));
 const session={id:new Uint8Array(16).fill(4),async request(op,body){
  const info=[publicKey,target.identityHash,delivery,generation];
  if(op===OPERATION.AUTHOR_INFO)return info;
  if(op===OPERATION.AUTHOR_PROVE)return [...info,await target.sign(authorProofMessage(this.id,body[0],publicKey,generation))];
  if(op===OPERATION.IDENTITY_RESTORE_FORMATS)return [0,1];
  assert.equal(op,OPERATION.IDENTITY_BACKUP_RESTORE);restoreCount++;
  assert.equal(body[0],7);assert.deepEqual(body[1],publicKey);assert.equal(body[4],true);
  const decoded=await verifyIdentityBackupPayload([body[2],body[3]],{verified:true,publicKey:await identity.getPublicKey(),generation:1});
  try{assert.equal(decoded.format,1);assert.deepEqual(decoded.privateKey,key);assert.deepEqual(decoded.identityHash,identity.identityHash);}finally{decoded.privateKey.fill(0);}
  if(reject)throw Object.assign(Error('storage rejected'),{code:4});
  return [0,8];
 }};
 return {key,identity,session,change(){generation++;},reject(){reject=true;},count:()=>restoreCount};
}
test('strict official binary length and nonzero components reject before USB',async()=>{
 let calls=0;
 for(const bytes of [new Uint8Array(0),new Uint8Array(63),new Uint8Array(65),new Uint8Array(128),new Uint8Array(64),Uint8Array.from({length:64},(_,i)=>i<32?1:0)])
  await assert.rejects(previewReticulumIdentity(bytes,{session:{request(){calls++;}}}),e=>e.code==='IDENTITY_BACKUP_FORMAT_INVALID');
 assert.equal(calls,0);
});
test('official64 seed preview preserves identity/address and exposes public data only',async()=>{
 const f=await fixture(),copy=f.key.slice(),preview=await previewReticulumIdentity(f.key);
 assert.equal(preview.metadata.identityHash,Buffer.from(f.identity.identityHash).toString('hex'));
 const prefix=(await Identity.fullHash(new TextEncoder().encode('lxmf.delivery'))).slice(0,10);
 assert.equal(preview.metadata.delivery,Buffer.from(await Identity.truncatedHash(Uint8Array.from([...prefix,...f.identity.identityHash]))).toString('hex'));
 assert.deepEqual(f.key,copy);assert.equal('privateKey' in preview.metadata,false);assert.equal(preview.metadata.format,1);
 preview.close();await assert.rejects(preview.restore({consent:true}),e=>e.code==='IDENTITY_BACKUP_PREVIEW_CLOSED');
});
test('live consent sends signed64 seed through existing generation-bound restore',async()=>{
 const f=await fixture(),preview=await previewReticulumIdentity(f.key,{session:f.session,operations});
 await assert.rejects(preview.restore(),e=>e.code==='IDENTITY_BACKUP_CONSENT_REQUIRED');assert.equal(f.count(),0);
 const result=await preview.restore({consent:true});assert.equal(result.state,'reboot-required');assert.equal(result.expectation.generation,8);
 assert.equal(result.expectation.identityHash,Buffer.from(f.identity.identityHash).toString('hex'));assert.equal(f.count(),1);assert.equal(preview.closed,true);
});
test('changed target generation prevents any restore request',async()=>{
 const f=await fixture(),preview=await previewReticulumIdentity(f.key,{session:f.session,operations});f.change();
 await assert.rejects(preview.restore({consent:true}),e=>e.code==='IDENTITY_BACKUP_TARGET_CHANGED');assert.equal(f.count(),0);assert.equal(preview.closed,true);
});
test('explicit storage rejection never reports restored and disposes secret preview',async()=>{
 const f=await fixture(),preview=await previewReticulumIdentity(f.key,{session:f.session,operations});f.reject();
 await assert.rejects(preview.restore({consent:true}),e=>e.code===4);assert.equal(preview.closed,true);assert.equal(f.count(),1);
});
test('missing seed capability and aborted preview cannot write',async()=>{
 const f=await fixture(),preview=await previewReticulumIdentity(f.key,{session:f.session});assert.equal(preview.metadata.restoreSupported,false);
 await assert.rejects(preview.restore({consent:true}),e=>e.code==='IDENTITY_RESTORE_FORMAT_UNSUPPORTED');preview.close();assert.equal(f.count(),0);
 const controller=new AbortController();controller.abort();await assert.rejects(previewReticulumIdentity(f.key,{signal:controller.signal}),e=>e.name==='AbortError');
});
