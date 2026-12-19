// Pasa los parametros de la URL como argumentos de linea de comandos del motor:
//   Brakeza3D.html?project=../assets/projects/TutorialsProject.json&log-console
// key=value -> --key value ; key suelto -> --key ; "set" se puede repetir
var Module = Module || {};
(function () {
    if (typeof location === 'undefined' || !location.search) return;
    var args = [];
    new URLSearchParams(location.search).forEach(function (value, key) {
        args.push('--' + key);
        if (value !== '') args.push(value);
    });
    Module['arguments'] = (Module['arguments'] || []).concat(args);
})();
