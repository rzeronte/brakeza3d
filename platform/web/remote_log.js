// --pre-js de depuración (-DBRAKEZA_WEB_REMOTE_LOG=ON): copia cada línea de stdout/stderr al servidor de
// platform/web/serve.py con una petición síncrona, para poder leer el log aunque la pestaña se quede colgada.
(function () {
  function send(kind, text) {
    try {
      var xhr = new XMLHttpRequest();
      xhr.open('POST', '/__log', false);
      xhr.send(kind + ' ' + text);
    } catch (e) {}
  }
  var prevPrint = Module['print'], prevErr = Module['printErr'];
  Module['print'] = function (t) { send('OUT', t); if (prevPrint) prevPrint(t); else console.log(t); };
  Module['printErr'] = function (t) { send('ERR', t); if (prevErr) prevErr(t); else console.error(t); };
})();
