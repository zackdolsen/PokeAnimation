var REPO_BASE_URL = 'https://raw.githubusercontent.com/zackdolsen/PokeAnimation/master/docs';
var MANIFEST_URL = REPO_BASE_URL + '/pokemon-manifest.json';
var PERSISTED_SELECTION_KEY = 'selected_pokemon_id';

var Clay = require('@rebble/clay');
var UPNG = require('upng-js');
var buildClayConfig = require('./clay-config');

var fallbackPokemonOptions = [
  { id: 0, name: 'Victini', frame_manifest_url: REPO_BASE_URL + '/frames/victini/manifest.json' },
  { id: 1, name: 'Togekiss', frame_manifest_url: REPO_BASE_URL + '/frames/togekiss/manifest.json' },
  { id: 2, name: 'Oshowatt', frame_manifest_url: REPO_BASE_URL + '/frames/oshowatt/manifest.json' },
  { id: 3, name: 'Snivy', frame_manifest_url: REPO_BASE_URL + '/frames/snivy/manifest.json' },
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
    typeof entry.frame_manifest_url === 'string' &&
    entry.frame_manifest_url.length > 0;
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
  var chunkSize = 48;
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
      window.setTimeout(sendNextChunk, 60);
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
      window.setTimeout(sendNextFrame, 200);
    });
  }

  sendNextFrame();
}

function sendFrameSequenceFromManifest(pokemonName, frameManifest) {
  if (!frameManifest || !Array.isArray(frameManifest.frames) || !frameManifest.frames.length) {
    console.warn('Frame manifest missing frames for', pokemonName);
    return false;
  }

  var frames = frameManifest.frames;
  sendDownloadStatus('sending_frames', pokemonName);
  sendFrameSequenceMeta(frames.length, pokemonName);

  var frameIndex = 0;
  function sendNextFrame() {
    if (frameIndex >= frames.length) {
      sendDownloadStatus('downloaded', pokemonName);
      return;
    }

    var frameInfo = frames[frameIndex];
    ajax({ url: frameInfo.url, method: 'GET', type: 'arraybuffer' }, function(data) {
      console.log('Downloaded frame', frameIndex, 'for', pokemonName, 'size', data.byteLength);
      sendFrameChunks(pokemonName, {
        bytes: new Uint8Array(data),
        delay: frameInfo.delay || 100,
        index: frameIndex,
      }, function() {
        frameIndex++;
        window.setTimeout(sendNextFrame, 200);
      });
    }, function(error) {
      console.error('Failed to download frame', frameIndex, 'for', pokemonName, error);
      sendDownloadStatus('download_failed', pokemonName);
    });
  }

  sendNextFrame();
  return true;
}

function decodeApngFrames(arrayBuffer, callback, failureCallback) {
  try {
    decodeApngFramesWithUpng(arrayBuffer, callback, function(upngError) {
      if (typeof Blob === 'function' && typeof Image !== 'undefined' && typeof document !== 'undefined') {
        decodeApngFramesWithCanvas(arrayBuffer, callback, failureCallback);
        return;
      }

      failureCallback(upngError);
    });
  } catch (error) {
    failureCallback(error);
  }
}

function decodeApngFramesWithCanvas(arrayBuffer, callback, failureCallback) {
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

function decodeApngFramesWithUpng(arrayBuffer, callback, failureCallback) {
  try {
    var bytes = arrayBuffer instanceof Uint8Array ? arrayBuffer : new Uint8Array(arrayBuffer);
    var image = UPNG.decode(bytes);
    if (!image || !image.width || !image.height) {
      throw new Error('APNG decode failed');
    }

    var rgbaFrames = UPNG.toRGBA8(image);
    if (!rgbaFrames || !rgbaFrames.length) {
      throw new Error('No frames decoded');
    }

    var delays = [];
    if (image.frames && image.frames.length) {
      for (var i = 0; i < image.frames.length; i++) {
        delays.push(image.frames[i].delay || 100);
      }
    }

    var frames = [];
    for (var frameIndex = 0; frameIndex < rgbaFrames.length; frameIndex++) {
      var encoded = UPNG.encode(
        [rgbaFrames[frameIndex]],
        image.width,
        image.height,
        0,
        [delays[frameIndex] || 100]
      );
      frames.push({
        bytes: new Uint8Array(encoded),
        delay: delays[frameIndex] || 100,
        index: frameIndex,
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
  var chunkSize = 48;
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
      window.setTimeout(sendNext, 60);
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

  if (!pokemon.frame_manifest_url) {
    console.error('Missing frame manifest URL for', pokemon.name);
    sendDownloadStatus('download_failed', pokemon.name);
    return;
  }

  sendDownloadStatus('downloading', pokemon.name);
  sendDownloadStatus('fetching', pokemon.name);

  ajax({ url: pokemon.frame_manifest_url, method: 'GET', type: 'json' }, function(frameManifest) {
    console.log('Downloaded frame manifest for', pokemon.name);
    if (!sendFrameSequenceFromManifest(pokemon.name, frameManifest)) {
      sendDownloadStatus('download_failed', pokemon.name);
    }
  }, function(error) {
    console.error('Frame manifest download failed:', error);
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
