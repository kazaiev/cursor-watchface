// PebbleKit JS entrypoint — Clay handles the rest.
//
// Loading `pebble-clay` and handing it the schema is enough to wire
// up the showConfiguration event, render the HTML page, and round-trip
// the values to the watchapp via AppMessage.

var Clay = require('pebble-clay');
var clayConfig = require('./config');
var clay = new Clay(clayConfig);
