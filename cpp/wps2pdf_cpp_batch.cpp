// wps2pdf-cpp —— 纯 C++ Writer → PDF / 另存
// 用法: wps2pdf-cpp [-o DIR] [-y] [--pages N-M] [--bookmarks] [--pdfa]
//                   [--to 格式] [--password 口令] [--retry N] 文件...
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QString>
#include <QElapsedTimer>
#include <cstdio>
#include <unistd.h>
#include <wps/wpsapi.h>

using namespace wpsapi;

static VARIANT *argMissing() {
    static VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_ERROR;
    V_ERROR(&v) = 0x80020004;
    return &v;
}

static VARIANT mkBool(bool b) {
    VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_BOOL;
    V_BOOL(&v) = b ? VARIANT_TRUE : VARIANT_FALSE;
    return v;
}

static VARIANT mkStr(const QString &s) {
    VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_BSTR;
    V_BSTR(&v) = SysAllocString((const OLECHAR *)s.utf16());
    return v;
}

static const char *errName(long hr) {
    switch ((unsigned)hr) {
        case 0: return "S_OK";
        case 0x80004005: return "E_FAIL";
        case 0x80004003: return "E_POINTER";
        case 0x80004002: return "E_NOINTERFACE";
        case 0x80004001: return "E_NOTIMPL";
        case 0x80070005: return "E_ACCESSDENIED（文件被占用/无权限）";
        case 0x80010105: return "RPC_E_SERVERFAULT（WPS 服务端拒绝，常见于路径/目录不存在）";
        case 0x80000008: return "E_OUTOFMEMORY / WPS 启动失败";
        default: return "未知错误";
    }
}

static QString lowerSuffix(const QString &path) {
    return QFileInfo(path).suffix().toLower();
}

static bool pdfaConvert(const QString &path) {
    QString tmp = path + ".pdfa.tmp";
    QString cmd = QString("gs -dSAFER -dPDFA=2 -dBATCH -dNOPAUSE "
                          "-sColorConversionStrategy=RGB -sDEVICE=pdfwrite "
                          "-dPDFACompatibilityPolicy=1 -sOutputFile='%1' '%2' "
                          ">/dev/null 2>&1").arg(tmp, path);
    int rc = system(cmd.toLocal8Bit().constData());
    if (rc == 0 && QFile::exists(tmp) && QFileInfo(tmp).size() > 0) {
        QFile::remove(path);
        return QFile::rename(tmp, path);
    }
    QFile::remove(tmp);
    return false;
}

static bool isOoxmlEncrypted(const QString &path, const QString &ext) {
    if (ext != "docx" && ext != "docm" && ext != "dotx" &&
        ext != "xlsx" && ext != "xlsm" && ext != "pptx" && ext != "pptm")
        return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray h = f.read(4);
    return h.size() == 4 && (unsigned char)h[0] == 0xD0 &&
           (unsigned char)h[1] == 0xCF && (unsigned char)h[2] == 0x11 &&
           (unsigned char)h[3] == 0xE0;
}

static bool supported(const QString &ext) {
    static const char *ok[] = {"doc", "docx", "wps", "wpt", "dot", "dotx",
                               "rtf", "odt", "txt", "html", "htm", nullptr};
    for (int i = 0; ok[i]; ++i)
        if (ext == ok[i]) return true;
    return false;
}

static bool rebuildApp(IKRpcClient *&rpc, _Application *&app) {
    rpc = nullptr;
    app = nullptr;
    if (createWpsRpcInstance(&rpc) != S_OK || !rpc) return false;
    rpc->setStartTimeout(30000000);
    if (rpc->getWpsApplication((IUnknown **)&app) != S_OK || !app) return false;
    app->put_DisplayAlerts(wdAlertsNone);
    return true;
}

struct ConvOpts {
    int range = 0;
    int from = 0;
    int to = 0;
    int bookmarks = 0;
    int target = 0;
    int pdfa = 0;
    int info = 0;
    QString ext = "pdf";
    QString password;
};

static int convertOne(_Application *app, const QString &src, const QString &dst,
                      const ConvOpts &opt) {
    Documents *docs = nullptr;
    if (app->get_Documents(&docs) != S_OK || !docs) return -1;

    VARIANT file = mkStr(src);
    VARIANT ro = mkBool(true);
    VARIANT pwd;
    VariantInit(&pwd);
    if (!opt.password.isEmpty()) {
        pwd = mkStr(opt.password);
    } else {
        V_VT(&pwd) = VT_ERROR;
        V_ERROR(&pwd) = 0x80020004;
    }

    _Document *doc = nullptr;
    HRESULT hr = docs->Open(&file, argMissing(), &ro, argMissing(), &pwd,
                            argMissing(), argMissing(), argMissing(), argMissing(),
                            argMissing(), argMissing(), argMissing(), argMissing(),
                            argMissing(), argMissing(), argMissing(),
                            (Document **)&doc);
    if (hr != S_OK || !doc) return (int)hr;

    if (!opt.info) {
        long pages = 0;
        doc->ComputeStatistics(wdStatisticPages, argMissing(), &pages);
        printf("[开始] %s (%ld 页)\n", src.toLocal8Bit().constData(), pages);
        fflush(stdout);
    }

    if (opt.info) {
        BSTR nm = nullptr, pth = nullptr;
        doc->get_Name(&nm);
        doc->get_Path(&pth);
        long pages = 0;
        doc->ComputeStatistics(wdStatisticPages, argMissing(), &pages);
        printf("=== %s\n", src.toLocal8Bit().constData());
        printf("  名称: %s\n", nm ? QString::fromUtf16((const ushort *)nm).toLocal8Bit().constData() : "?");
        printf("  路径: %s\n", pth ? QString::fromUtf16((const ushort *)pth).toLocal8Bit().constData() : "?");
        printf("  页数: %ld\n", pages);
        VARIANT zero;
        VariantInit(&zero);
        V_VT(&zero) = VT_I4;
        V_I4(&zero) = 0;
        doc->Close(&zero, argMissing(), argMissing());
        return 0;
    }

    if (opt.target != 0) {
        VARIANT out = mkStr(dst);
        VARIANT fmt;
        VariantInit(&fmt);
        V_VT(&fmt) = VT_I4;
        V_I4(&fmt) = opt.target;
        hr = doc->SaveAs2(&out, &fmt, argMissing(), argMissing(), argMissing(),
                          argMissing(), argMissing(), argMissing(), argMissing(),
                          argMissing(), argMissing(), argMissing(), argMissing(),
                          argMissing(), argMissing(), argMissing(), argMissing());
    } else {
        BSTR out = SysAllocString((const OLECHAR *)dst.utf16());
        typedef HRESULT (*ExportFn)(_Document *, BSTR, int, short, int, int,
                                    int, int, int, short, short, int, short,
                                    short, short, VARIANT *);
        void **vt = *(void ***)doc;
        ExportFn fn = (ExportFn)vt[417];
        hr = fn(doc, out, wdExportFormatPDF, 0, wdExportOptimizeForPrint,
                opt.range, opt.from, opt.to, wdExportDocumentContent, 1, 1,
                opt.bookmarks, 1, 1, opt.pdfa, argMissing());
    }

    VARIANT zero;
    VariantInit(&zero);
    V_VT(&zero) = VT_I4;
    V_I4(&zero) = 0;
    doc->Close(&zero, argMissing(), argMissing());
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
        } else if (a == "--bookmarks") {
            opt.bookmarks = wdExportCreateHeadingBookmarks;
        } else if (a == "--pdfa") {
            opt.pdfa = 1;
        } else if (a == "--retry") {
            if (++i < argc) retry = QString::fromLocal8Bit(argv[i]).toInt();
            if (retry < 1) retry = 1;
        } else if (a == "--password") {
            if (++i < argc) opt.password = QString::fromLocal8Bit(argv[i]);
        } else if (a == "--pages") {
            if (++i >= argc) { fprintf(stderr, "--pages 需要参数\n"); return 2; }
            QString p = QString::fromLocal8Bit(argv[i]);
            int dash = p.indexOf('-');
            if (dash < 0) {
                opt.from = opt.to = p.toInt();
            } else {
                opt.from = p.left(dash).toInt();
                opt.to = p.mid(dash + 1).toInt();
            }
            opt.range = wdExportFromTo;
        } else if (a == "--info") {
            opt.info = 1;
        } else if (a == "--to") {
            if (++i >= argc) { fprintf(stderr, "--to 需要参数\n"); return 2; }
            QString t = QString::fromLocal8Bit(argv[i]).toLower();
            opt.ext = t;
            if (t == "docx") opt.target = wdFormatXMLDocument;
            else if (t == "doc") opt.target = wdFormatDocument;
            else if (t == "rtf") opt.target = wdFormatRTF;
            else if (t == "txt") opt.target = wdFormatText;
            else if (t == "html") opt.target = wdFormatHTML;
            else if (t == "odt") opt.target = wdFormatOpenDocumentText;
            else opt.target = 0;
        } else {
            files << a;
        }
    }
    if (files.isEmpty()) {
        fprintf(stderr, "用法: %s [-o DIR] [-y] [--pages N-M] [--bookmarks] "
                        "[--pdfa] [--to 格式] [--password 口令] [--retry N] 文件...\n",
                argv[0]);
        return 2;
    }

    IKRpcClient *rpc = nullptr;
    if (createWpsRpcInstance(&rpc) != S_OK || !rpc) {
        fprintf(stderr, "createWpsRpcInstance 失败\n");
        return 1;
    }
    rpc->setStartTimeout(30000000); // 30s
    _Application *app = nullptr;
    if (rpc->getWpsApplication((IUnknown **)&app) != S_OK || !app) {
        for (int i = 0; i < 3 && !app; ++i) {
            sleep(2);
            rebuildApp(rpc, app);
        }
        if (!app) {
            fprintf(stderr, "getWpsApplication 失败\n");
            return 1;
        }
    }
    app->put_DisplayAlerts(wdAlertsNone);

    int failed = 0;
    for (const QString &src : files) {
        QFileInfo fi(src);
        if (!fi.exists()) {
            fprintf(stderr, "FAIL %s 不存在\n", src.toLocal8Bit().constData());
            ++failed;
            continue;
        }
        if (!supported(lowerSuffix(src))) {
            fprintf(stderr, "SKIP %s (不支持的格式)\n", src.toLocal8Bit().constData());
            continue;
        }
        if (opt.password.isEmpty() && isOoxmlEncrypted(src, lowerSuffix(src))) {
            fprintf(stderr, "FAIL %s 是加密文档，需要 --password\n",
                    src.toLocal8Bit().constData());
            ++failed;
            continue;
        }
        QString dir = outdir.isEmpty() ? fi.absolutePath() : outdir;
        QDir().mkpath(dir);
        QString dst = QDir(dir).absoluteFilePath(fi.completeBaseName() + "." + opt.ext);
        if (QFileInfo::exists(dst) && !overwrite && !opt.info) {
            printf("SKIP %s (已存在)\n", dst.toLocal8Bit().constData());
            continue;
        }

        if (opt.info) {
            convertOne(app, fi.absoluteFilePath(), dst, opt);
            continue;
        }
        QElapsedTimer timer;
        timer.start();
        int hr = -1;
        for (int attempt = 0; attempt < retry; ++attempt) {
            hr = convertOne(app, fi.absoluteFilePath(), dst, opt);
            if (hr == 0) break;
            if (hr != 0 && !rebuildApp(rpc, app)) break;
            if (attempt + 1 < retry)
                fprintf(stderr, "RETRY %s (%d/%d) hr=0x%x\n",
                        src.toLocal8Bit().constData(), attempt + 1, retry,
                        (unsigned)hr);
        }
        if (hr == 0 && opt.pdfa && opt.target == 0) {
            if (!pdfaConvert(dst))
                fprintf(stderr, "WARN %s PDF/A 后处理失败\n",
                        dst.toLocal8Bit().constData());
        }
        if (hr == 0) {
            printf("OK   %s -> %s  (%.1fs)\n",
                   fi.absoluteFilePath().toLocal8Bit().constData(),
                   dst.toLocal8Bit().constData(), timer.elapsed() / 1000.0);
            fflush(stdout);
        } else {
            fprintf(stderr, "FAIL %s hr=0x%x (%s)\n",
                    src.toLocal8Bit().constData(), (unsigned)hr, errName(hr));
            ++failed;
        }
    }
    app->Quit(argMissing(), argMissing(), argMissing());
    return failed ? 1 : 0;
}
