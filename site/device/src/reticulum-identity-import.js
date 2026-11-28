import {Identity} from '@reticulum/core';
import {encodeIdentityBackupPayload,identityBackupSigningBytes} from './identity-backup-payload.js';
import {previewSignedDeviceIdentity} from './identity-backup-preview.js';

// Official RNS Identity.to_file(): X25519 private32 followed by Ed25519 seed32.
// Only public metadata escapes the existing short-lived restore preview.
export async function previewReticulumIdentity(input,options={}){
 if(!(input instanceof Uint8Array)||input.length!==64||!input.subarray(0,32).some(Boolean)||!input.subarray(32).some(Boolean))throw Object.assign(Error('Invalid Reticulum private-key file'),{code:'IDENTITY_BACKUP_FORMAT_INVALID'});
 const key=input.slice();let identity,payload,message,signature;
 try{
  identity=await Identity.fromPrivateKey(key);
  const publicKey=await identity.getPublicKey(),prefix=(await Identity.fullHash(new TextEncoder().encode('lxmf.delivery'))).slice(0,10);
  const delivery=await Identity.truncatedHash(Uint8Array.from([...prefix,...identity.identityHash]));
  // Raw RNS files have no generation. This is the signed container version's
  // source generation only; restore binds/advances the live target generation.
  payload=encodeIdentityBackupPayload({format:1,publicKey,privateKey:key,identityHash:identity.identityHash,delivery,generation:1});
  message=identityBackupSigningBytes(payload);signature=await identity.sign(message);
  return await previewSignedDeviceIdentity([payload,signature],options);
 }finally{
  key.fill(0);payload?.fill(0);message?.fill(0);signature?.fill(0);
  if(identity){identity.x25519Priv=null;identity.ed25519Priv=null;}
 }
}
