// wps2pdf-et —— ET（表格）→ PDF / 另存
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QString>
#include <QElapsedTimer>
#include <cstdio>
#include <unistd.h>
#include <et/etapi.h>

using namespace etapi;

static VARIANT argMissingV() {
    static VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_ERROR;
    V_ERROR(&v) = 0x80020004;
    return v;
}

static VARIANT makeStr(const QString &s) {
    VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_BSTR;
    V_BSTR(&v) = SysAllocString((const OLECHAR *)s.utf16());
    return v;
}

static bool isOoxmlEncrypted(const QString &path, const QString &ext) {
    if (ext != "xlsx" && ext != "xlsm") return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray h = f.read(4);
    return h.size() == 4 && (unsigned char)h[0] == 0xD0 &&
           (unsigned char)h[1] == 0xCF && (unsigned char)h[2] == 0x11 &&
           (unsigned char)h[3] == 0xE0;
}

static const char *errName(long hr) {
    switch ((unsigned)hr) {
        case 0: return "S_OK";
        case 0x80004005: return "E_FAIL";
        case 0x80070005: return "E_ACCESSDENIED（文件被占用/无权限）";
        case 0x80010105: return "RPC_E_SERVERFAULT（路径/目录问题或服务端拒绝）";
        case 0x80000008: return "E_OUTOFMEMORY / 启动失败";
        default: return "未知错误";
    }
}

static bool rebuildApp(IKRpcClient *&rpc, _Application *&app) {
    rpc = nullptr;
    app = nullptr;
    if (createEtRpcInstance(&rpc) != S_OK || !rpc) return false;
    rpc->setStartTimeout(30000000);
    if (rpc->getEtApplication((IUnknown **)&app) != S_OK || !app) return false;
    app->put_DisplayAlerts(0, VARIANT_FALSE);
    return true;
}

struct ConvOpts {
    int target = 0;
    int info = 0;
    QString ext = "pdf";
    QString password;
};

static int convertOne(_Application *app, const QString &src, const QString &dst,
                      const ConvOpts &opt) {
    Workbooks *wbs = nullptr;
    if (app->get_Workbooks(&wbs) != S_OK || !wbs) return -1;
    BSTR s = SysAllocString((const OLECHAR *)src.utf16());
    VARIANT pwd = argMissingV();
    if (!opt.password.isEmpty()) pwd = makeStr(opt.password);
    _Workbook *wb = nullptr;
    HRESULT hr = wbs->Open(s, argMissingV(), argMissingV(), argMissingV(),
                           pwd, argMissingV(), argMissingV(), argMissingV(),
                           argMissingV(), argMissingV(), argMissingV(),
                           argMissingV(), argMissingV(), argMissingV(),
                           argMissingV(), 0, (Workbook **)&wb);
    if (hr != S_OK || !wb) return (int)hr;

    if (!opt.info) {
        Sheets *sh0 = nullptr;
        long cnt = 0;
        if (wb->get_Sheets(&sh0) == S_OK && sh0) sh0->get_Count(&cnt);
        printf("[开始] %s (%ld 工作表)\n", src.toLocal8Bit().constData(), cnt);
        fflush(stdout);
    }

    if (opt.info) {
        BSTR nm = nullptr, pth = nullptr;
        wb->get_Name(&nm);
        wb->get_Path(0, &pth);
        Sheets *sh = nullptr;
        long cnt = 0;
        if (wb->get_Sheets(&sh) == S_OK && sh) sh->get_Count(&cnt);
        printf("=== %s\n", src.toLocal8Bit().constData());
        printf("  名称: %s\n", nm ? QString::fromUtf16((const ushort *)nm).toLocal8Bit().constData() : "?");
        printf("  路径: %s\n", pth ? QString::fromUtf16((const ushort *)pth).toLocal8Bit().constData() : "?");
        printf("  工作表: %ld\n", cnt);
        VARIANT z;
        VariantInit(&z);
        V_VT(&z) = VT_I4;
        V_I4(&z) = 0;
        wb->Close(z, argMissingV(), argMissingV(), 0);
        return 0;
    }

    if (opt.target != 0) {
        VARIANT out = makeStr(dst);
        VARIANT fmt;
        VariantInit(&fmt);
        V_VT(&fmt) = VT_I4;
        V_I4(&fmt) = opt.target;
        hr = wb->SaveAs(out, fmt, argMissingV(), argMissingV(), argMissingV(),
                        argMissingV(), (XlSaveAsAccessMode)0, argMissingV(),
                        argMissingV(), argMissingV(), argMissingV(),
                        argMissingV(), 0);
    } else {
        VARIANT out = makeStr(dst);
        hr = wb->ExportAsFixedFormat(xlTypePDF, out, argMissingV(),
                                     argMissingV(), argMissingV(),
                                     argMissingV(), argMissingV(),
                                     argMissingV(), argMissingV());
    }
    VARIANT zero;
    VariantInit(&zero);
    V_VT(&zero) = VT_I4;
    V_I4(&zero) = 0;
    wb->Close(zero, argMissingV(), argMissingV(), 0);
    return (int)hr;
}

int main(int argc, char **argv) {
    QCoreApplication qapp(argc, argv);
    QString outdir;
    bool overwrite = false;
    int retry = 1;
    ConvOpts opt;
    QStringList files;
    for (int i = 1; i < argc; ++i) {
        QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "-o" || a == "--outdir") {
            if (++i < argc) outdir = QString::fromLocal8Bit(argv[i]);
        } else if (a == "-y" || a == "--overwrite") {
            overwrite = true;
        } else if (a == "--retry") {
            if (++i < argc) retry = QString::fromLocal8Bit(argv[i]).toInt();
            if (retry < 1) retry = 1;
        } else if (a == "--password") {
            if (++i < argc) opt.password = QString::fromLocal8Bit(argv[i]);
        } else if (a == "--info") {
            opt.info = 1;
        } else if (a == "--to") {
            if (++i >= argc) return 2;
            QString t = QString::fromLocal8Bit(argv[i]).toLower();
            opt.ext = t;
            if (t == "xlsx") opt.target = xlOpenXMLWorkbook;
            else if (t == "xls") opt.target = xlWorkbookNormal;
            else if (t == "csv") opt.target = xlCSV;
            else opt.target = 0;
        } else {
            files << a;
        }
    }
    if (files.isEmpty()) return 2;

    IKRpcClient *rpc = nullptr;
    if (createEtRpcInstance(&rpc) != S_OK || !rpc) return 1;
    rpc->setStartTimeout(30000000); // 30s
    _Application *app = nullptr;
    if (rpc->getEtApplication((IUnknown **)&app) != S_OK || !app) {
        for (int i = 0; i < 3 && !app; ++i) {
            sleep(2);
            rebuildApp(rpc, app);
        }
    }
    if (!app) return 1;
    app->put_DisplayAlerts(0, VARIANT_FALSE);

    int failed = 0;
    for (const QString &src : files) {
        QFileInfo fi(src);
        if (!fi.exists()) { ++failed; continue; }
        if (opt.password.isEmpty() &&
            isOoxmlEncrypted(fi.absoluteFilePath(), fi.suffix().toLower())) {
            fprintf(stderr, "FAIL %s 是加密文档，需要 --password\n",
                    src.toLocal8Bit().constData());
            ++failed;
            continue;
        }
        QString dir = outdir.isEmpty() ? fi.absolutePath() : outdir;
        QDir().mkpath(dir);
        QString dst = QDir(dir).absoluteFilePath(fi.completeBaseName() + "." + opt.ext);
        if (QFileInfo::exists(dst) && !overwrite && !opt.info) {
            printf("SKIP %s\n", dst.toLocal8Bit().constData());
            continue;
        }
        if (opt.info) { convertOne(app, fi.absoluteFilePath(), dst, opt); continue; }
        QElapsedTimer timer;
        timer.start();
        int hr = -1;
        for (int attempt = 0; attempt < retry; ++attempt) {
            hr = convertOne(app, fi.absoluteFilePath(), dst, opt);
            if (hr == 0) break;
            if (hr != 0 && !rebuildApp(rpc, app)) break;
        }
        if (hr == 0) {
            printf("OK   %s -> %s  (%.1fs)\n", src.toLocal8Bit().constData(),
                   dst.toLocal8Bit().constData(), timer.elapsed() / 1000.0);
            fflush(stdout);
        } else {
            fprintf(stderr, "FAIL %s hr=0x%x (%s)\n", src.toLocal8Bit().constData(),
                    (unsigned)hr, errName(hr));
            ++failed;
        }
    }
    app->Quit();
    return failed ? 1 : 0;
}
