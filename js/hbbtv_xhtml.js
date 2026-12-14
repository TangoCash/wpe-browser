/*
 * HbbTV applications are XHTML, served as application/vnd.hbbtv.xhtml+xml.
 * WebKit shows that as a generic XML document, where createElement() makes
 * elements in no namespace - plain elements without style, events of HTML
 * elements and the like. In such a document with an XHTML root, create
 * XHTML elements, as in an application/xhtml+xml document.
 */
(function () {
    var XHTML = 'http://www.w3.org/1999/xhtml';

    function xmlDocument(doc) {
        var type = doc.contentType || '';
        return /\+xml$/i.test(type) && type.toLowerCase() !== 'application/xhtml+xml';
    }

    if (!xmlDocument(document))
        return;

    var createElement = Document.prototype.createElement;
    Document.prototype.createElement = function (name, options) {
        if (xmlDocument(this) && (!this.documentElement || this.documentElement.namespaceURI === XHTML))
            return this.createElementNS(XHTML, String(name).toLowerCase(), options);
        return createElement.apply(this, arguments);
    };
})();
