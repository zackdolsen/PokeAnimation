const fs = require('fs');
const path = require('path');
const UPNG = require('upng-js');

const ROOT = path.resolve(__dirname, '..');
const SOURCE_DIR = path.join(ROOT, 'resources', 'apngs');
const DOCS_DIR = path.join(ROOT, 'docs');
const FRAMES_DIR = path.join(DOCS_DIR, 'frames');
const MANIFEST_PATH = path.join(DOCS_DIR, 'pokemon-manifest.json');
const BASE_URL = 'https://raw.githubusercontent.com/zackdolsen/PokeAnimation/master/docs';

function slugify(name) {
  return String(name).trim().toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '');
}

function getDelay(frame, fallback) {
  if (!frame) {
    return fallback;
  }

  if (typeof frame.delay === 'number' && frame.delay > 0) {
    return frame.delay;
  }

  if (Array.isArray(frame.delays) && frame.delays.length > 0) {
    const first = frame.delays[0];
    if (typeof first === 'number' && first > 0) {
      return first;
    }
  }

  return fallback;
}

function main() {
  const manifest = JSON.parse(fs.readFileSync(MANIFEST_PATH, 'utf8'));
  if (!manifest || !Array.isArray(manifest.pokemon)) {
    throw new Error('pokemon-manifest.json is invalid');
  }

  fs.mkdirSync(FRAMES_DIR, { recursive: true });

  const updatedPokemon = manifest.pokemon.map((entry) => {
    const slug = slugify(entry.name);
    const sourcePath = path.join(SOURCE_DIR, `${slug}.png`);

    const frameDir = path.join(FRAMES_DIR, slug);
    fs.mkdirSync(frameDir, { recursive: true });

    const frameManifestPath = path.join(frameDir, 'manifest.json');
    let frameManifest = null;

    if (fs.existsSync(sourcePath)) {
      const data = fs.readFileSync(sourcePath);
      const arrayBuffer = data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength);
      const image = UPNG.decode(arrayBuffer);
      const rgbaFrames = UPNG.toRGBA8(image);
      if (!rgbaFrames || !rgbaFrames.length) {
        throw new Error(`No frames decoded for ${entry.name}`);
      }

      frameManifest = {
        width: image.width,
        height: image.height,
        frames: [],
      };

      for (let frameIndex = 0; frameIndex < rgbaFrames.length; frameIndex++) {
        const frameDelay = getDelay(image.frames && image.frames[frameIndex], 100);
        const encoded = UPNG.encode([rgbaFrames[frameIndex]], image.width, image.height, 0, [frameDelay]);
        const frameName = `frame-${String(frameIndex).padStart(3, '0')}.png`;
        fs.writeFileSync(path.join(frameDir, frameName), Buffer.from(encoded));
        frameManifest.frames.push({
          url: `${BASE_URL}/frames/${slug}/${frameName}`,
          delay: frameDelay,
        });
      }
    } else {
      if (!fs.existsSync(frameManifestPath)) {
        throw new Error(`Missing frame manifest for ${entry.name}: ${frameManifestPath}`);
      }

      frameManifest = JSON.parse(fs.readFileSync(frameManifestPath, 'utf8'));
      if (!frameManifest || !Array.isArray(frameManifest.frames) || !frameManifest.frames.length) {
        throw new Error(`Frame manifest is invalid for ${entry.name}: ${frameManifestPath}`);
      }

      frameManifest.frames = frameManifest.frames.map((frame, frameIndex) => ({
        url: `${BASE_URL}/frames/${slug}/frame-${String(frameIndex).padStart(3, '0')}.png`,
        delay: getDelay(frame, 100),
      }));
    }

    fs.writeFileSync(frameManifestPath, `${JSON.stringify(frameManifest, null, 2)}\n`);

    return {
      frame_manifest_url: `${BASE_URL}/frames/${slug}/manifest.json`,
      id: entry.id,
      name: entry.name,
    };
  });

  const outputManifest = {
    ...manifest,
    pokemon: updatedPokemon,
  };

  fs.writeFileSync(MANIFEST_PATH, `${JSON.stringify(outputManifest, null, 2)}\n`);
  console.log(`Generated frame manifests for ${updatedPokemon.length} pokemon.`);
}

main();
