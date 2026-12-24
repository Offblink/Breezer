#include "core/CompatProbe.h"

namespace tb {

QString compatProbeScript()
{
    return QStringLiteral(R"JS((function () {
  var v = document.createElement('video');
  var a = document.createElement('audio');
  function can(t) { try { return v.canPlayType(t); } catch (e) { return 'err'; } }
  function canA(t) { try { return a.canPlayType(t); } catch (e) { return 'err'; } }
  function ms(t) {
    try { return typeof MediaSource !== 'undefined' && MediaSource.isTypeSupported(t); }
    catch (e) { return false; }
  }
  function hasWebGL(version) {
    try { return !!document.createElement('canvas').getContext(version); }
    catch (e) { return false; }
  }
  var out = {
    ua: navigator.userAgent,
    platform: navigator.platform || '',
    languages: navigator.languages || [],
    devicePixelRatio: window.devicePixelRatio,
    innerWidth: window.innerWidth,
    innerHeight: window.innerHeight,
    screen: {
      width: screen.width, height: screen.height,
      availWidth: screen.availWidth, availHeight: screen.availHeight,
      colorDepth: screen.colorDepth
    },
    canMp4Avc: can('video/mp4; codecs="avc1.42E01E"'),
    canMp4AvcHigh: can('video/mp4; codecs="avc1.640028"'),
    canMp4Aac: canA('audio/mp4; codecs="mp4a.40.2"'),
    canMp4AvcAac: can('video/mp4; codecs="avc1.42E01E, mp4a.40.2"'),
    canWebmVp9: can('video/webm; codecs="vp9"'),
    canWebmOpus: canA('audio/webm; codecs="opus"'),
    canHevc: can('video/mp4; codecs="hvc1.1.6.L93.B0"'),
    canAv1: can('video/mp4; codecs="av01.0.08M.08"'),
    hasMS: typeof MediaSource !== 'undefined',
    msAvc: ms('video/mp4; codecs="avc1.42E01E"'),
    msAvcHigh: ms('video/mp4; codecs="avc1.640028"'),
    msAac: ms('audio/mp4; codecs="mp4a.40.2"'),
    msMp4: ms('video/mp4; codecs="avc1.42E01E, mp4a.40.2"'),
    msVp9: ms('video/webm; codecs="vp9"'),
    msAv1: ms('video/mp4; codecs="av01.0.08M.08"'),
    hasWebGL: hasWebGL('webgl'),
    hasWebGL2: hasWebGL('webgl2'),
    hasWebGPU: !!navigator.gpu,
    hasWasm: typeof WebAssembly === 'object',
    hasServiceWorker: 'serviceWorker' in navigator,
    hasCaches: typeof caches !== 'undefined',
    hasIndexedDB: typeof indexedDB !== 'undefined',
    hasRTCPeerConnection: typeof RTCPeerConnection !== 'undefined',
    hasMediaDevices: !!(navigator.mediaDevices && navigator.mediaDevices.getUserMedia),
    hasGetDisplayMedia: !!(navigator.mediaDevices && navigator.mediaDevices.getDisplayMedia),
    hasFileSystemAccess: typeof window.showOpenFilePicker === 'function',
    hasWebAuthn: typeof PublicKeyCredential !== 'undefined',
    hasBroadcastChannel: typeof BroadcastChannel !== 'undefined',
    secureContext: window.isSecureContext,
    url: location.href
  };
  return JSON.stringify(out);
})()
)JS");
}

QString viewportProbeScript()
{
    return QStringLiteral(R"JS((function () {
  return JSON.stringify({
    url: location.href,
    innerWidth: window.innerWidth,
    innerHeight: window.innerHeight,
    outerWidth: window.outerWidth,
    outerHeight: window.outerHeight,
    devicePixelRatio: window.devicePixelRatio,
    screenX: window.screenX,
    screenY: window.screenY,
    screen: { width: screen.width, height: screen.height },
    visualViewport: window.visualViewport ? {
      width: window.visualViewport.width,
      height: window.visualViewport.height,
      scale: window.visualViewport.scale
    } : null
  });
})()
)JS");
}

} // namespace tb
