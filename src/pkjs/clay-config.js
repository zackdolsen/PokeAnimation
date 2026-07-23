module.exports = function buildClayConfig(pokemonOptions, selectedId, manifestInfo) {
  manifestInfo = manifestInfo || {};

  var options = pokemonOptions.map(function(pokemon) {
    return {
      label: pokemon.name,
      value: String(pokemon.id),
    };
  });

  var defaultValue = options.length ? options[0].value : '0';
  if (selectedId !== null && selectedId !== undefined) {
    defaultValue = String(selectedId);
  }

  var sourceText = manifestInfo.source === 'manifest' ? 'Catalog source: online manifest' : 'Catalog source: fallback list';
  var detailParts = [];

  if (manifestInfo.version !== null && manifestInfo.version !== undefined) {
    detailParts.push('version ' + String(manifestInfo.version));
  }
  detailParts.push(String(options.length) + ' entries');
  if (manifestInfo.loadedAt) {
    detailParts.push('loaded ' + manifestInfo.loadedAt);
  }

  var statusText = sourceText + ' (' + detailParts.join(', ') + ')';

  return [
    {
      type: 'heading',
      defaultValue: 'PokeAnimation',
      size: 2,
    },
    {
      type: 'text',
      defaultValue: 'Choose which Pokemon to display. New entries from pokemon-manifest.json appear automatically when available.',
    },
    {
      type: 'text',
      defaultValue: statusText,
    },
    {
      type: 'section',
      items: [
        {
          type: 'select',
          messageKey: 'pokemon_id',
          label: 'Pokemon',
          defaultValue: defaultValue,
          options: options,
        },
      ],
    },
    {
      type: 'submit',
      defaultValue: 'Save',
    },
  ];
};
