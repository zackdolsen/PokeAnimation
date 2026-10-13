var GITHUB_BASE_URL = 'https://zackdolsen.github.io/PokeAnimation';
var MANIFEST_URL = GITHUB_BASE_URL + '/pokemon-manifest.json';
var PERSISTED_SELECTION_KEY = 'selected_pokemon_id';

var Clay = require('@rebble/clay');
var buildClayConfig = require('./clay-config');
var UPNG = require('upng-js');

var fallbackPokemonOptions = [
  { id: 0, name: 'Victini', apng_url: GITHUB_BASE_URL + '/Victini.png' },
  { id: 1, name: 'Togekiss', apng_url: GITHUB_BASE_URL + '/togekiss.png' },
  { id: 2, name: 'Oshowatt', apng_url: GITHUB_BASE_URL + '/Oshowatt.png' },
  { id: 3, name: 'Snivy', apng_url: GITHUB_BASE_URL + '/Snivy.png' },
];

var pokemonOptions = fallbackPokemonOptions.slice();
var manifestInfo = {
  source: 'fallback',
  version: null,
  loadedAt: null,
};
var clay = new Clay(buildClayConfig(pokemonOptions, getStoredSelectionId(), manifestInfo), null, { autoHandleEvents: false });

function ajax(opts, success, failure) {
  var xhr = new XMLHttpRequest();
  xhr.open(opts.method || 'GET', opts.url, true);

  if (opts.type === 'arraybuffer') {
    xhr.responseType = 'arraybuffer';
  }

  xhr.onload = function() {
    if (xhr.status < 200 || xhr.status >= 300) {
      failure({ status: xhr.status, responseText: xhr.responseText });
      return;
    }

    if (opts.type === 'json') {
      try {
        success(JSON.parse(xhr.responseText));
      } catch (err) {
        failure(err);
      }
      return;
    }

    if (opts.type === 'arraybuffer') {
      success(xhr.response);
      return;
    }

    success(xhr.responseText);
  };

  xhr.onerror = function(error) {
    failure(error);
  };

  xhr.send(opts.data || null);
}

function sendDownloadStatus(status, pokemonName) {
  var dict = { download_status: status };
  if (pokemonName) {
    dict.pokemon_name = pokemonName;
  }
  Pebble.sendAppMessage(dict, function() {
    console.log('Sent download status:', status, pokemonName);
  }, function(error) {
    console.error('Send download status failed:', error);
  });
}

function getStoredSelectionId() {
  var raw = localStorage.getItem(PERSISTED_SELECTION_KEY);
  if (raw === null || raw === undefined || raw === '') {
    return null;
  }
  var parsed = parseInt(raw, 10);
  return isNaN(parsed) ? null : parsed;
}

function setStoredSelectionId(selectionId) {
  localStorage.setItem(PERSISTED_SELECTION_KEY, String(selectionId));
}

function isValidPokemonEntry(entry) {
  return entry &&
    typeof entry.id === 'number' &&
    typeof entry.name === 'string' &&
    entry.name.length > 0 &&
    ((typeof entry.apng_url === 'string' && entry.apng_url.length > 0) ||
      (typeof entry.frame_manifest_url === 'string' && entry.frame_manifest_url.length > 0));
}

function applyManifestEntries(entries) {
  var valid = entries.filter(isValidPokemonEntry);
  if (!valid.length) {
    return false;
  }

  pokemonOptions = valid.map(function(entry) {
    return {
      id: entry.id,
      name: entry.name,
      apng_url: entry.apng_url,
      frame_manifest_url: entry.frame_manifest_url,
    };
  });
  return true;
}

function loadPokemonManifest(callback) {
  ajax({ url: MANIFEST_URL, method: 'GET', type: 'json' }, function(payload) {
    if (payload && Array.isArray(payload.pokemon) && applyManifestEntries(payload.pokemon)) {
      console.log('Manifest loaded with', pokemonOptions.length, 'pokemon');
      manifestInfo.source = 'manifest';
      manifestInfo.version = payload.version !== undefined ? payload.version : null;
      manifestInfo.loadedAt = new Date().toISOString();
      callback(true);
      return;
    }

    console.warn('Manifest invalid, using fallback list');
    pokemonOptions = fallbackPokemonOptions.slice();
    manifestInfo.source = 'fallback';
    manifestInfo.version = payload && payload.version !== undefined ? payload.version : null;
    manifestInfo.loadedAt = new Date().toISOString();
    callback(false);
  }, function(error) {
    console.warn('Manifest fetch failed, using fallback list', error);
    pokemonOptions = fallbackPokemonOptions.slice();
    manifestInfo.source = 'fallback';
    manifestInfo.version = null;
    manifestInfo.loadedAt = new Date().toISOString();
    callback(false);
  });
}

function refreshClayConfig() {
  clay.config = buildClayConfig(pokemonOptions, getStoredSelectionId(), manifestInfo);
}

function getPokemonById(selectionId) {
  for (var i = 0; i < pokemonOptions.length; i++) {
    if (pokemonOptions[i].id === selectionId) {
      return pokemonOptions[i];
    }
  }
  return null;
}

function getFallbackSelectionId() {
  return pokemonOptions.length ? pokemonOptions[0].id : 0;
}

function base64Encode(bytes) {
  // pypkjs on emulator does not always provide btoa.
  if (typeof btoa === 'function') {
    var binary = '';
    var len = bytes.length;
    for (var i = 0; i < len; i++) {
      binary += String.fromCharCode(bytes[i]);
    }
    return btoa(binary);
  }

  var chars = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  var out = '';
  for (var j = 0; j < bytes.length; j += 3) {
    var b0 = bytes[j];
    var b1 = (j + 1 < bytes.length) ? bytes[j + 1] : 0;
    var b2 = (j + 2 < bytes.length) ? bytes[j + 2] : 0;
    var n = (b0 << 16) | (b1 << 8) | b2;

    out += chars[(n >> 18) & 63];
    out += chars[(n >> 12) & 63];
    out += (j + 1 < bytes.length) ? chars[(n >> 6) & 63] : '=';
    out += (j + 2 < bytes.length) ? chars[n & 63] : '=';
  }
  return out;
}

function base64Decode(base64) {
  var binary = atob(base64);
  var len = binary.length;
  var bytes = new Uint8Array(len);
  for (var i = 0; i < len; i++) {
    bytes[i] = binary.charCodeAt(i);
  }
  return bytes;
}

function dataURLToBytes(dataURL) {
  var base64 = dataURL.split(',')[1];
  return base64Decode(base64);
}

function arraysEqual(a, b) {
  if (a.length !== b.length) return false;
  for (var i = 0, len = a.length; i < len; i++) {
    if (a[i] !== b[i]) return false;
  }
  return true;
}

function sendFrameChunk(frameIndex, frameDelay, frameSize, chunkStart, totalChunks, chunk, pokemonName) {
  var dict = {
    frame_index: frameIndex,
    frame_delay: frameDelay,
    image_size: frameSize,
    chunk_start: chunkStart,
    chunk_total: totalChunks,
    frame_data: chunk,
  };
  Pebble.sendAppMessage(dict, function() {
    console.log('Sent frame', frameIndex, 'chunk start', chunkStart, 'size', frameSize);
  }, function(error) {
    console.error('Send frame chunk failed:', frameIndex, error);
    sendDownloadStatus('download_failed', pokemonName);
  });
}

function sendFrameChunkWithRetry(frameIndex, frameDelay, frameSize, chunkStart, totalChunks, chunk, pokemonName, retriesLeft, onSuccess, onFailure) {
  var dict = {
    frame_index: frameIndex,
    frame_delay: frameDelay,
    image_size: frameSize,
    chunk_start: chunkStart,
    chunk_total: totalChunks,
    frame_data: chunk,
  };

  Pebble.sendAppMessage(dict, function() {
    console.log('Sent frame', frameIndex, 'chunk start', chunkStart, 'size', frameSize);
    if (onSuccess) {
      onSuccess();
    }
  }, function(error) {
    console.error('Send frame chunk failed:', frameIndex, 'chunk', chunkStart, 'retries left', retriesLeft, error);
    if (retriesLeft > 0) {
      window.setTimeout(function() {
        sendFrameChunkWithRetry(frameIndex, frameDelay, frameSize, chunkStart, totalChunks, chunk, pokemonName, retriesLeft - 1, onSuccess, onFailure);
      }, 120);
      return;
    }

    sendDownloadStatus('download_failed', pokemonName);
    if (onFailure) {
      onFailure(error);
    }
  });
}

function sendFrameChunks(pokemonName, frame, done) {
  var bytes = frame.bytes;
  var chunkSize = 192;
  var totalChunks = Math.ceil(bytes.length / chunkSize);
  var frameIndex = frame.index;
  var frameSize = bytes.length;
  var chunkIndex = 0;
  var failed = false;

  function sendNextChunk() {
    if (failed) {
      return;
    }

    if (chunkIndex >= totalChunks) {
      console.log('Frame', frameIndex, 'sent');
      if (done) {
        done();
      }
      return;
    }

    var start = chunkIndex * chunkSize;
    var end = Math.min(start + chunkSize, frameSize);
    var payload = base64Encode(bytes.subarray(start, end));
    sendFrameChunkWithRetry(frameIndex, frame.delay, frameSize, start, totalChunks, payload, pokemonName, 4, function() {
      chunkIndex++;
      window.setTimeout(sendNextChunk, 40);
    }, function() {
      failed = true;
    });
  }

  sendNextChunk();
}

function sendFrameSequenceMeta(frameCount, pokemonName) {
  var dict = { frame_count: frameCount };
  if (pokemonName) {
    dict.pokemon_name = pokemonName;
  }
  Pebble.sendAppMessage(dict, function() {
    console.log('Sent frame sequence metadata, count:', frameCount);
  }, function(error) {
    console.error('Send frame sequence metadata failed:', error);
    sendDownloadStatus('download_failed', pokemonName);
  });
}

function sendDecodedFrames(pokemonName, frames) {
  sendDownloadStatus('sending_frames', pokemonName);
  sendFrameSequenceMeta(frames.length, pokemonName);

  var frameIndex = 0;
  function sendNextFrame() {
    if (frameIndex >= frames.length) {
      sendDownloadStatus('downloaded', pokemonName);
      return;
    }
    sendFrameChunks(pokemonName, frames[frameIndex], function() {
      frameIndex++;
      window.setTimeout(sendNextFrame, 80);
    });
  }

  sendNextFrame();
}

function downloadManifestFrames(pokemon, callback, failureCallback) {
  ajax({ url: pokemon.frame_manifest_url, method: 'GET', type: 'json' }, function(manifest) {
    if (!manifest || !Array.isArray(manifest.frames) || !manifest.frames.length) {
      failureCallback(new Error('Frame manifest is empty or invalid'));
      return;
    }

    var frames = [];
    function downloadNextFrame(frameIndex) {
      if (frameIndex >= manifest.frames.length) {
        callback(frames);
        return;
      }

      var entry = manifest.frames[frameIndex];
      if (!entry || typeof entry.url !== 'string' || !entry.url.length) {
        failureCallback(new Error('Invalid frame URL at index ' + frameIndex));
        return;
      }

      ajax({ url: entry.url, method: 'GET', type: 'arraybuffer' }, function(data) {
        var delay = typeof entry.delay === 'number' && entry.delay > 0 ? Math.max(10, Math.round(entry.delay)) : 100;
        frames.push({ bytes: new Uint8Array(data), delay: delay, index: frameIndex });
        downloadNextFrame(frameIndex + 1);
      }, failureCallback);
    }

    downloadNextFrame(0);
  }, failureCallback);
}

function decodeApngFrames(arrayBuffer, callback, failureCallback) {
  try {
    var blob = new Blob([arrayBuffer], { type: 'image/png' });
    var url = URL.createObjectURL(blob);
    var img = new Image();
    img.onload = function() {
      var width = img.width;
      var height = img.height;
      var canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      var ctx = canvas.getContext('2d');
      if (!ctx) {
        throw new Error('Canvas 2D not available');
      }

      var frames = [];
      var delays = [];
      var lastPixels = null;
      var firstPixels = null;
      var lastChangeTime = performance.now();
      var startTime = lastChangeTime;
      var loopDetected = false;
      var sampleCount = 0;
      var maxSamples = 400;
      var sampleInterval = 20;

      function capture() {
        ctx.clearRect(0, 0, width, height);
        ctx.drawImage(img, 0, 0);
        var current = ctx.getImageData(0, 0, width, height).data;
        var now = performance.now();

        if (!lastPixels) {
          lastPixels = new Uint8Array(current);
          firstPixels = new Uint8Array(current);
          frames.push({ bytes: dataURLToBytes(canvas.toDataURL('image/png')), delay: 0, index: frames.length });
          delays.push(0);
          lastChangeTime = now;
        } else if (!arraysEqual(current, lastPixels)) {
          var delay = Math.max(10, Math.round(now - lastChangeTime));
          if (delays.length) {
            delays[delays.length - 1] = delay;
            frames[frames.length - 1].delay = delay;
          }
          lastChangeTime = now;
          lastPixels = new Uint8Array(current);
          if (arraysEqual(current, firstPixels) && frames.length > 1) {
            loopDetected = true;
          } else {
            frames.push({ bytes: dataURLToBytes(canvas.toDataURL('image/png')), delay: 0, index: frames.length });
            delays.push(0);
          }
        }

        sampleCount++;
        if (loopDetected || sampleCount >= maxSamples || now - startTime > 10000) {
          if (frames.length && frames[frames.length - 1].delay === 0) {
            frames[frames.length - 1].delay = delays.length > 1 ? delays[delays.length - 2] : 100;
          }
          URL.revokeObjectURL(url);
          if (frames.length === 0) {
            failureCallback(new Error('No frames decoded'));
          } else {
            callback(frames);
          }
          return;
        }

        window.setTimeout(capture, sampleInterval);
      }

      capture();
    };
    img.onerror = function(error) {
      URL.revokeObjectURL(url);
      failureCallback(error);
    };
    img.src = url;
  } catch (error) {
    failureCallback(error);
  }
}

function decodeApngFramesWithUPNG(arrayBuffer, callback, failureCallback) {
  try {
    var decoded = UPNG.decode(arrayBuffer);
    var rgbaFrames = UPNG.toRGBA8(decoded);
    if (!rgbaFrames || !rgbaFrames.length) {
      throw new Error('No frames decoded by UPNG');
    }

    var frames = [];
    for (var i = 0; i < rgbaFrames.length; i++) {
      var delay = 100;
      if (decoded.frames && decoded.frames[i] && decoded.frames[i].delay !== undefined) {
        var rawDelay = decoded.frames[i].delay;
        if (typeof rawDelay === 'number' && rawDelay > 0) {
          delay = Math.max(10, Math.round(rawDelay));
        }
      }

      var rgba = new Uint8Array(rgbaFrames[i]);
      var framePng = UPNG.encode([rgba.buffer], decoded.width, decoded.height, 0);
      frames.push({
        bytes: new Uint8Array(framePng),
        delay: delay,
        index: i,
      });
    }

    callback(frames);
  } catch (error) {
    failureCallback(error);
  }
}

function sendRawImage(pokemonName, data) {
  sendDownloadStatus('sending_raw', pokemonName);
  var bytes = new Uint8Array(data);
  var chunkSize = 192;
  var totalChunks = Math.ceil(bytes.length / chunkSize);
  var size = bytes.length;
  var chunkIndex = 0;

  function sendRawChunkWithRetry(start, payload, retriesLeft, onSuccess, onFailure) {
    var dict = {
      chunk_total: totalChunks,
      chunk_start: start,
      image_size: size,
      image_chunk: payload,
    };

    Pebble.sendAppMessage(dict, function() {
      console.log('Sent raw chunk', chunkIndex, 'of', totalChunks);
      onSuccess();
    }, function(error) {
      console.error('Send raw chunk failed:', error, 'retries left', retriesLeft);
      if (retriesLeft > 0) {
        window.setTimeout(function() {
          sendRawChunkWithRetry(start, payload, retriesLeft - 1, onSuccess, onFailure);
        }, 120);
        return;
      }
      sendDownloadStatus('download_failed', pokemonName);
      onFailure(error);
    });
  }

  function sendNext() {
    if (chunkIndex >= totalChunks) {
      sendDownloadStatus('downloaded', pokemonName);
      return;
    }

    var start = chunkIndex * chunkSize;
    var end = Math.min(start + chunkSize, size);
    var payload = base64Encode(bytes.subarray(start, end));
    sendRawChunkWithRetry(start, payload, 4, function() {
      chunkIndex++;
      window.setTimeout(sendNext, 40);
    }, function() {
      // failed status already sent in retry handler
    });
  }

  sendNext();
}

function sendPokemonSelection(selectionId) {
  var dict = { pokemon_id: selectionId };
  Pebble.sendAppMessage(dict, function() {
    console.log('Sent pokemon selection:', selectionId);
    setStoredSelectionId(selectionId);
    startRemoteDownload(selectionId);
  }, function(error) {
    console.error('AppMessage failed:', error);
    sendDownloadStatus('download_failed');
  });
}

function startRemoteDownload(selectionId) {
  var pokemon = getPokemonById(selectionId);
  if (!pokemon) {
    console.warn('Selection not found in options:', selectionId);
    return;
  }
  sendDownloadStatus('downloading', pokemon.name);
  sendDownloadStatus('fetching', pokemon.name);

  if (pokemon.frame_manifest_url) {
    downloadManifestFrames(pokemon, function(frames) {
      sendDownloadStatus('fetched', pokemon.name);
      sendDecodedFrames(pokemon.name, frames);
    }, function(error) {
      console.error('Remote frame download failed:', error);
      sendDownloadStatus('download_failed', pokemon.name);
    });
    return;
  }

  var url = pokemon.apng_url;

  ajax({ url: url, method: 'GET', type: 'arraybuffer' }, function(data) {
    console.log('Downloaded remote sprite for', pokemon.name, 'size', data.byteLength);
    sendDownloadStatus('fetched', pokemon.name);

    // Emulator pypkjs often lacks browser primitives needed for APNG frame decode.
    if (typeof Blob !== 'function' || typeof Image === 'undefined' || typeof document === 'undefined') {
      console.log('APNG frame decode unavailable in this runtime, trying UPNG decoder');
      decodeApngFramesWithUPNG(data, function(frames) {
        console.log('UPNG decoded APNG into', frames.length, 'frames');
        if (frames.length > 1) {
          sendDecodedFrames(pokemon.name, frames);
        } else {
          console.log('UPNG produced one frame, sending raw image instead');
          sendRawImage(pokemon.name, data);
        }
      }, function(error) {
        console.warn('UPNG decode failed, sending raw image fallback', error);
        sendRawImage(pokemon.name, data);
      });
      return;
    }

    decodeApngFrames(data, function(frames) {
      console.log('Decoded APNG into', frames.length, 'frames');
      if (frames.length > 1) {
        sendDecodedFrames(pokemon.name, frames);
      } else {
        console.log('APNG decode produced one frame, sending raw image instead');
        sendRawImage(pokemon.name, data);
      }
    }, function(error) {
      console.warn('APNG decoding failed, sending raw image fallback', error);
      sendRawImage(pokemon.name, data);
    });
  }, function(error) {
    console.error('Remote download failed:', error);
    sendDownloadStatus('download_failed', pokemon.name);
  });
}

function ensureSelectionAndDownload() {
  var storedSelectionId = getStoredSelectionId();
  var selectedId = storedSelectionId;
  if (selectedId === null || !getPokemonById(selectedId)) {
    selectedId = getFallbackSelectionId();
  }
  sendPokemonSelection(selectedId);
}

Pebble.addEventListener('ready', function() {
  console.log('PebbleKit JS ready');
  loadPokemonManifest(function(loaded) {
    refreshClayConfig();
    sendDownloadStatus(loaded ? 'manifest_loaded' : 'manifest_fallback');
    sendDownloadStatus('companion_ready');
  });
});

Pebble.addEventListener('appmessage', function(e) {
  console.log('AppMessage received', JSON.stringify(e.payload));
  if (e.payload.download_status && e.payload.download_status === 'request_list') {
    loadPokemonManifest(function(loaded) {
      refreshClayConfig();
      sendDownloadStatus(loaded ? 'manifest_loaded' : 'manifest_fallback');
      ensureSelectionAndDownload();
    });
  }
});

Pebble.addEventListener('showConfiguration', function() {
  loadPokemonManifest(function(loaded) {
    refreshClayConfig();
    sendDownloadStatus(loaded ? 'manifest_loaded' : 'manifest_fallback');
    Pebble.openURL(clay.generateUrl());
  });
});

Pebble.addEventListener('webviewclosed', function(e) {
  if (!e || !e.response) {
    return;
  }

  var settings = clay.getSettings(e.response, false);
  if (!settings || !settings.pokemon_id || settings.pokemon_id.value === undefined || settings.pokemon_id.value === null) {
    return;
  }

  var selectedId = parseInt(settings.pokemon_id.value, 10);
  if (isNaN(selectedId)) {
    console.error('Invalid pokemon_id from config:', settings.pokemon_id.value);
    return;
  }

  loadPokemonManifest(function(loaded) {
    sendDownloadStatus(loaded ? 'manifest_loaded' : 'manifest_fallback');
    sendPokemonSelection(selectedId);
  });
});
