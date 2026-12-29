import fs from "node:fs";

const idxPath = "C:/Users/AT-austin/.dsh/profiles/desktop/node_modules/dsh-connect-workbuddy/lib/index.js";
const hbPath = "C:/Users/AT-austin/.dsh/profiles/desktop/node_modules/dsh-connect-workbuddy/lib/host-heartbeat-C5LW4ZG9.js";
const dnPath = "C:/Users/AT-austin/.dsh/profiles/desktop/node_modules/billion-context/dist/agent/dsh-native.js";

const count = (s, sub) => s.split(sub).length - 1;
let idx = fs.readFileSync(idxPath, "utf8");

// 1) WorkBuddy shim: capture the bili conversation header from the outer loopback request.
const markerLine = "const sessionConversationId = readSessionConversationId(req);";
if (count(idx, markerLine) !== 1) throw new Error("markerLine count=" + count(idx, markerLine));
const markerAdd = markerLine + "\n\t\tconst biliConvRaw = req.headers[\"x-bili-plugin-conversation\"];\n\t\tconst biliConversation = typeof biliConvRaw === \"string\" && biliConvRaw.trim().length > 0 && biliConvRaw.trim().length <= 256 ? biliConvRaw.trim() : void 0;";
idx = idx.replace(markerLine, markerAdd);

// 2) Pass it through to the upstream client on both chatStream call sites.
const chatCall = "client.chatStream(target, body, signal, sessionConversationId)";
if (count(idx, chatCall) !== 2) throw new Error("chatCall count=" + count(idx, chatCall));
idx = idx.replaceAll(chatCall, "client.chatStream(target, body, signal, sessionConversationId, biliConversation)");
fs.writeFileSync(idxPath, idx, "utf8");

// 3) WorkBuddy upstream client: accept the fifth argument and stamp bili attribution headers.
let hb = fs.readFileSync(hbPath, "utf8");
const sig = "async chatStream(credential, bodyJson, signal, sessionConversationId) {";
if (count(hb, sig) !== 1) throw new Error("sig count=" + count(hb, sig));
hb = hb.replace(sig, "async chatStream(credential, bodyJson, signal, sessionConversationId, biliConversation) {");
const hdrAnchor = "\t\t\t\t...chatHeaders(credential, identity, sessionConversationId !== void 0 && sessionConversationId !== \"\" ? sessionConversationId : identity.stableConversationId === true ? deriveStableConversationId(bodyJson) : void 0),\n\t\t\t\t\"Authorization\": `Bearer ${credential.accessToken}`";
if (count(hb, hdrAnchor) !== 1) throw new Error("hdrAnchor count=" + count(hb, hdrAnchor));
const hdrAdd = "\t\t\t\t...chatHeaders(credential, identity, sessionConversationId !== void 0 && sessionConversationId !== \"\" ? sessionConversationId : identity.stableConversationId === true ? deriveStableConversationId(bodyJson) : void 0),\n\t\t\t\t...(biliConversation !== void 0 && biliConversation !== \"\" ? { \"x-bili-plugin\": \"dsh\", \"x-bili-plugin-conversation\": biliConversation } : {}),\n\t\t\t\t\"Authorization\": `Bearer ${credential.accessToken}`";
hb = hb.replace(hdrAnchor, hdrAdd);
fs.writeFileSync(hbPath, hb, "utf8");

// 4) bili dsh-native: accept a request that already carries valid bili attribution headers.
let dn = fs.readFileSync(dnPath, "utf8");
const anchor = "state.takeoverGate=(url,body,init)=>{if(matchModelEndpoint(getDeclaredModelEndpoints(),url)!==void 0)return true;const attr=attributionOf(ctx);if(attr.state===\"ok\"){threwStreak=0;threwGiveUpNoticed=false;hostDyingNoticed=false;noteAttrRecovery();return true}if(attr.state===\"none\"){if(init===void 0){threwStreak=0;threwGiveUpNoticed=false;return refuseUnattributed(url,attr,body,init)}return maybeNegotiatedClaim(url,init).then(claimed=>{if(claimed!==void 0){return true}threwStreak=0;threwGiveUpNoticed=false;return refuseUnattributed(url,attr,body,init)})}";
if (count(dn, anchor) !== 1) throw new Error("gate anchor count=" + count(dn, anchor));
const helpers = "const headerAttributedSession=init=>{try{if(init===void 0||init.headers===void 0)return void 0;const h=new Headers(init.headers);const marker=h.get(\"x-bili-plugin\");const sid=h.get(\"x-bili-plugin-conversation\");if(typeof marker!==\"string\"||marker.length===0)return void 0;if(typeof sid!==\"string\")return void 0;const trimmed=sid.trim();if(trimmed.length===0||trimmed.length>256||!/^[A-Za-z0-9._:-]+$/.test(trimmed))return void 0;return trimmed}catch{return void 0}};const headerAttributionNoted=new Set;const noteHeaderAttribution=(sid,url)=>{const key=sid+\"\\0\"+gateKeyOf(url);if(headerAttributionNoted.has(key))return;if(headerAttributionNoted.size>=64)headerAttributionNoted.clear();headerAttributionNoted.add(key);persistClientEvent(`bili-native-dsh: takeover gate accepted a request attributed by its x-bili-plugin-conversation header (sid=${sid}, ${maskUrlForDiagnostics(gateKeyOf(url))}) \\u2014 compression and guards stay armed`)};";
const oldNone = "if(attr.state===\"none\"){if(init===void 0){threwStreak=0;threwGiveUpNoticed=false;return refuseUnattributed(url,attr,body,init)}return maybeNegotiatedClaim(url,init).then(claimed=>{if(claimed!==void 0){return true}threwStreak=0;threwGiveUpNoticed=false;return refuseUnattributed(url,attr,body,init)})}";
const newNone = "if(attr.state===\"none\"){if(init===void 0){threwStreak=0;threwGiveUpNoticed=false;return refuseUnattributed(url,attr,body,init)}const headerSid=headerAttributedSession(init);if(headerSid!==void 0){threwStreak=0;threwGiveUpNoticed=false;hostDyingNoticed=false;noteAttrRecovery();noteHeaderAttribution(headerSid,url);return true}return maybeNegotiatedClaim(url,init).then(claimed=>{if(claimed!==void 0){return true}threwStreak=0;threwGiveUpNoticed=false;return refuseUnattributed(url,attr,body,init)})}";
let dnNew = anchor.replace(oldNone, newNone);
if (dnNew === anchor) throw new Error("none replacement failed");
dn = dn.replace(anchor, helpers + dnNew);
fs.writeFileSync(dnPath, dn, "utf8");

console.log("PATCH_OK");
