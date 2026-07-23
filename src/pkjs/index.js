var pokemonOptions = [
  { id: 0, name: 'Victini' },
  { id: 1, name: 'Togekiss' },
  { id: 2, name: 'Oshowatt' },
  { id: 3, name: 'Snivy' },
];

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

function base64Encode(bytes) {
  var binary = '';
  var len = bytes.length;
  for (var i = 0; i < len; i++) {
    binary += String.fromCharCode(bytes[i]);
  }
  return btoa(binary);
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
  if (pokemonName) {
    dict.pokemon_name = pokemonName;
  }
  Pebble.sendAppMessage(dict, function() {
    console.log('Sent frame', frameIndex, 'chunk start', chunkStart, 'size', frameSize);
  }, function(error) {
    console.error('Send frame chunk failed:', frameIndex, error);
    sendDownloadStatus('download_failed', pokemonName);
  });
}

function sendFrameChunks(pokemonName, frame) {
  var bytes = frame.bytes;
  var chunkSize = 80;
  var totalChunks = Math.ceil(bytes.length / chunkSize);
  var frameIndex = frame.index;
  var frameSize = bytes.length;
  var chunkIndex = 0;

  function sendNextChunk() {
    if (chunkIndex >= totalChunks) {
      console.log('Frame', frameIndex, 'sent');
      return;
    }

    var start = chunkIndex * chunkSize;
    var end = Math.min(start + chunkSize, frameSize);
    var payload = base64Encode(bytes.subarray(start, end));
    sendFrameChunk(frameIndex, frame.delay, frameSize, start, totalChunks, payload, pokemonName);
    chunkIndex++;
    window.setTimeout(sendNextChunk, 150);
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
  sendFrameSequenceMeta(frames.length, pokemonName);

  var frameIndex = 0;
  function sendNextFrame() {
    if (frameIndex >= frames.length) {
      sendDownloadStatus('downloaded', pokemonName);
      return;
    }
    sendFrameChunks(pokemonName, frames[frameIndex]);
    frameIndex++;
    window.setTimeout(sendNextFrame, 500);
  }

  sendNextFrame();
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

function sendRawImage(pokemonName, data) {
  var bytes = new Uint8Array(data);
  var chunkSize = 80;
  var totalChunks = Math.ceil(bytes.length / chunkSize);
  var size = bytes.length;
  var chunkIndex = 0;

  function sendNext() {
    if (chunkIndex >= totalChunks) {
      sendDownloadStatus('downloaded', pokemonName);
      return;
    }

    var start = chunkIndex * chunkSize;
    var end = Math.min(start + chunkSize, size);
    var payload = base64Encode(bytes.subarray(start, end));
    var dict = {
      image_chunk_index: chunkIndex,
      chunk_total: totalChunks,
      chunk_start: start,
      image_size: size,
      image_chunk: payload,
    };
    if (pokemonName) {
      dict.pokemon_name = pokemonName;
    }
    Pebble.sendAppMessage(dict, function() {
      console.log('Sent raw chunk', chunkIndex, 'of', totalChunks);
    }, function(error) {
      console.error('Send raw chunk failed:', error);
      sendDownloadStatus('download_failed', pokemonName);
      return;
    });
    chunkIndex++;
    window.setTimeout(sendNext, 150);
  }

  sendNext();
}

function sendPokemonSelection(selectionIndex) {
  var dict = { pokemon_id: selectionIndex };
  Pebble.sendAppMessage(dict, function() {
    console.log('Sent pokemon selection:', selectionIndex);
    startRemoteDownload(selectionIndex);
  }, function(error) {
    console.error('AppMessage failed:', error);
    sendDownloadStatus('download_failed');
  });
}

function startRemoteDownload(selectionIndex) {
  var pokemon = pokemonOptions[selectionIndex];
  var urlName = pokemon.name.toLowerCase();
  var url = 'https://example.com/pokemon/' + urlName + '.png';

  sendDownloadStatus('downloading', pokemon.name);

  ajax({ url: url, method: 'GET', type: 'arraybuffer' }, function(data) {
    console.log('Downloaded remote sprite for', pokemon.name, 'size', data.byteLength);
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

function showPokemonMenu() {
  var menu = new UI.Menu({
    sections: [{
      title: 'Choose Pokemon',
      items: pokemonOptions.map(function(pokemon) {
        return { title: pokemon.name };
      })
    }]
  });

  menu.on('select', function(e) {
    sendPokemonSelection(e.itemIndex);
  });

  menu.show();
}

Pebble.addEventListener('ready', function() {
  console.log('PebbleKit JS ready');
});

Pebble.addEventListener('appmessage', function(e) {
  console.log('AppMessage received', JSON.stringify(e.payload));
  if (e.payload.download_status && e.payload.download_status === 'request_list') {
    showPokemonMenu();
  }
});
