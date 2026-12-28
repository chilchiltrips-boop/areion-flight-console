import {board,validateManifest,imageMatchesBoard,digestHex} from '../firmware-release.js';
export const d4Board='AREION D4 F450';
export function validateD4(m){
  if(m?.board!==d4Board||m.protocol!==4)throw Error('Not an AREION D4 release');
  validateManifest({...m,board});return m;
}
async function asset(file,fetcher){const res=await fetcher(new URL('../d4-release/'+file,import.meta.url));if(!res.ok)throw Error('D4 release unavailable. Prepare the console online first.');return res;}
export async function loadD4Release(fetcher=fetch){
  const m=validateD4(await (await asset('manifest.json',fetcher)).json()),images={};
  await Promise.all(Object.entries(m.images).map(async ([key,meta])=>{
    const data=new Uint8Array(await (await asset(meta.file,fetcher)).arrayBuffer());
    if(data.length!==meta.bytes||await digestHex(data)!==meta.sha256||!imageMatchesBoard(key,data))throw Error('Integrity check failed for '+key);
    images[key]={...meta,data};
  }));
  return {version:m.version,images};
}
