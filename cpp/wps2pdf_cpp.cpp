// wps2pdf-cpp —— 不依赖 pywpsrpc，直接链接 WPS RPC SDK 转 PDF
#include <QCoreApplication>
#include <QString>
#include <cstdio>
#include <wps/wpsapi.h>

using namespace wpsapi;

static VARIANT *argMissing() {
    static VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_ERROR;
    V_ERROR(&v) = 0x80020004;
    return &v;
}

static VARIANT makeBool(bool b) {
    VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_BOOL;
    V_BOOL(&v) = b ? VARIANT_TRUE : VARIANT_FALSE;
    return v;
}

static VARIANT makeI4(int i) {
    VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_I4;
    V_I4(&v) = i;
    return v;
}

static VARIANT makeStr(const QString &s) {
    VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_BSTR;
    V_BSTR(&v) = SysAllocString((const OLECHAR *)s.utf16());
    return v;
}

int main(int argc, char **argv) {
    QCoreApplication qapp(argc, argv);
    if (argc < 3) {
        fprintf(stderr, "用法: %s 输入.docx 输出.pdf\n", argv[0]);
        return 2;
    }

    IKRpcClient *rpc = nullptr;
    HRESULT hr = createWpsRpcInstance(&rpc);
    if (hr != S_OK || !rpc) {
        fprintf(stderr, "createWpsRpcInstance 失败 0x%x\n", (unsigned)hr);
        return 1;
    }

    _Application *app = nullptr;
    hr = rpc->getWpsApplication((IUnknown **)&app);
    if (hr != S_OK || !app) {
        fprintf(stderr, "getWpsApplication 失败 0x%x\n", (unsigned)hr);
        return 1;
    }

    Documents *docs = nullptr;
    hr = app->get_Documents(&docs);
    if (hr != S_OK || !docs) {
        fprintf(stderr, "get_Documents 失败 0x%x\n", (unsigned)hr);
        return 1;
    }

    VARIANT src = makeStr(QString::fromLocal8Bit(argv[1]));
    VARIANT out = makeStr(QString::fromLocal8Bit(argv[2]));
    VARIANT ro = makeBool(true);
    VARIANT fmt = makeI4(wdExportFormatPDF);

    _Document *doc = nullptr;
    fprintf(stderr, "opening src...\n"); fflush(stderr);
    hr = docs->Open(&src, argMissing(), &ro, argMissing(), argMissing(),
                    argMissing(), argMissing(), argMissing(), argMissing(),
                    argMissing(), argMissing(), argMissing(), argMissing(),
                    argMissing(), argMissing(), argMissing(),
                    (Document **)&doc);
    fprintf(stderr, "open hr=0x%x doc=%p\n", (unsigned)hr, (void*)doc); fflush(stderr);
    if (hr != S_OK || !doc) {
        fprintf(stderr, "Open 失败 0x%x\n", (unsigned)hr);
        app->Quit(argMissing(), argMissing(), argMissing());
        return 1;
    }

    BSTR outStr = SysAllocString(
        (const OLECHAR *)QString::fromLocal8Bit(argv[2]).utf16());
    fprintf(stderr, "exporting...\n"); fflush(stderr);
    void **vt = *(void ***)doc;
    typedef HRESULT (*ExportFn)(_Document *, BSTR, WdExportFormat, VARIANT_BOOL,
                                WdExportOptimizeFor, WdExportRange, long, long,
                                WdExportItem, VARIANT_BOOL, VARIANT_BOOL,
                                WdExportCreateBookmarks, VARIANT_BOOL,
                                VARIANT_BOOL, VARIANT_BOOL, VARIANT *);
    ExportFn exportFn = (ExportFn)vt[414];
    hr = exportFn(doc, outStr, wdExportFormatPDF,
                  VARIANT_FALSE, wdExportOptimizeForPrint, wdExportAllDocument,
                  0, 0, wdExportDocumentContent, VARIANT_TRUE, VARIANT_TRUE,
                  wdExportCreateNoBookmarks, VARIANT_TRUE, VARIANT_TRUE,
                  VARIANT_FALSE, nullptr);
    if (hr != S_OK) {
        fprintf(stderr, "ExportAsFixedFormat 失败 0x%x\n", (unsigned)hr);
    } else {
        printf("OK %s -> %s\n", argv[1], argv[2]);
    }

    VARIANT zero = makeI4(0);
    doc->Close(&zero, argMissing(), argMissing());
    app->Quit(argMissing(), argMissing(), argMissing());
    return hr == S_OK ? 0 : 1;
}
