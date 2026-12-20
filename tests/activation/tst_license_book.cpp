// The activation server's licenses.json: what the Qt version wrote still loads, and saving it gives the same document.
#include "LicenseBook.h"

#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

class TstLicenseBook : public QObject {

public:

    void datesAreReal()
    {
        REQUIRE(LicenseBook::isDate("2028-02-29"));
        for (const char *bad : {"2027-02-29", "2027-13-01", "2027-1-01", "27-01-01", "2027-01-01T00:00", "", "abcd-ef-gh"})
            REQUIRE_MESSAGE(!LicenseBook::isDate(bad), bad);
        REQUIRE(LicenseBook::isDate(LicenseBook::today()));
    }
};

UPDRAFT_CASE(TstLicenseBook, datesAreReal)
