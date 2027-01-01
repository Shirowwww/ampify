// The fields of a protobuf message, as Spotify answers for its tracks and albums. `bytes` holds one character per byte.

function varintAt(bytes, at) {
  let value = 0;
  let scale = 1;
  for (let i = at; i < bytes.length; i++) {
    const byte = bytes.charCodeAt(i);
    value += (byte & 127) * scale;  // not a shift: a length of time may pass 32 bits
    if (byte < 128) return [value, i + 1];
    scale *= 128;
  }
  throw new RangeError("protobuf: cut short");
}

// Field number → its values in order: numbers, or the bytes of a text or of another message.
export function fieldsOf(bytes) {
  const fields = new Map();
  for (let at = 0; at < bytes.length;) {
    let tag;
    let value;
    [tag, at] = varintAt(bytes, at);
    const kind = tag % 8;
    if (kind === 0) {
      [value, at] = varintAt(bytes, at);
    } else {
      let length = kind === 1 ? 8 : 4;
      if (kind === 2) [length, at] = varintAt(bytes, at);
      else if (kind !== 1 && kind !== 5) throw new RangeError("protobuf: unknown kind " + kind);
      if (at + length > bytes.length) throw new RangeError("protobuf: cut short");
      value = bytes.slice(at, at + length);
      at += length;
    }
    const number = Math.floor(tag / 8);
    if (fields.has(number)) fields.get(number).push(value);
    else fields.set(number, [value]);
  }
  return fields;
}

export const firstOf = (fields, number, otherwise) => (fields.has(number) ? fields.get(number)[0] : otherwise);
export const allOf = (fields, number) => fields.get(number) || [];
export const textOf = (bytes) =>
  decodeURIComponent(bytes.replace(/[%\u0080-\u00ff]/g, (byte) => "%" + byte.charCodeAt(0).toString(16).padStart(2, "0")));
