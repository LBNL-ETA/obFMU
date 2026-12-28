/// Unit test for the optional RandomSeed element in obCoSim.xml.
/// Run with "make test" in the obFMU folder.
#include "ObOccupantBehavior.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

using std::string;

static int failures = 0;

static void check(bool ok, const string& name) {
	std::cerr << (ok ? "PASS: " : "FAIL: ") << name << "\n";
	if (!ok) failures++;
}

static const string PREFIX = "test_random_seed_tmp";
static const string OBXML = PREFIX + "_obXML.xml";
static const string OBCOSIM = PREFIX + "_obCoSim.xml";
static const string OUTPUT = PREFIX + "_by_Occupant.csv";

static void writeFile(const string& name, const string& text) {
	std::ofstream out(name.c_str());
	out << text;
}

static string readFile(const string& name) {
	std::ifstream in(name.c_str());
	std::stringstream s;
	s << in.rdbuf();
	return s.str();
}

static string transition(const string& type, const string& early, const string& typical) {
	return "<StatusTransitionEvent><EventType>" + type + "</EventType><EventOccurModel><NormalProbabilityModel>"
		"<EarlyOccurTime>" + early + "</EarlyOccurTime><TypicalOccurTime>" + typical + "</TypicalOccurTime>"
		"</NormalProbabilityModel></EventOccurModel></StatusTransitionEvent>";
}

static string stay(const string& space, const string& percent, const string& minutes) {
	return "<SpaceOccupancy><SpaceCategory>" + space + "</SpaceCategory><PercentTimePresence>" + percent +
		"</PercentTimePresence><Duration>PT" + minutes + "M</Duration></SpaceOccupancy>";
}

/// Two offices with 4 occupants each, one meeting room and one other room
static void writeObXML() {
	string offices[2], occupants;
	for (int i = 0; i < 8; i++) {
		string id = "Occupant_" + std::to_string(i);
		offices[i % 2] += "<OccupantID>" + id + "</OccupantID>";
		occupants += "<Occupant ID=\"" + id + "\"><LifeStyle>Norm</LifeStyle><JobType>Regular staff</JobType>"
			"<MovementBehaviorID>Staff</MovementBehaviorID></Occupant>";
	}
	writeFile(OBXML,
		"<?xml version=\"1.0\"?><OccupantBehavior ID=\"Test\" Version=\"1.3.2\">"
		"<Buildings><Building ID=\"Building_1\"><Type>Office</Type><Spaces ID=\"Spaces\">"
		"<Space ID=\"Outdoor\"><Type>Outdoor</Type></Space>"
		"<Space ID=\"Office_1\"><Type>OfficeShared</Type>" + offices[0] + "</Space>"
		"<Space ID=\"Office_2\"><Type>OfficeShared</Type>" + offices[1] + "</Space>"
		"<Space ID=\"Meeting_1\"><Type>MeetingRoom</Type><MeetingEvent><SeasonType>All</SeasonType><DayofWeek>Weekdays</DayofWeek>"
		"<MinNumOccupantsPerMeeting>2</MinNumOccupantsPerMeeting><MaxNumOccupantsPerMeeting>4</MaxNumOccupantsPerMeeting>"
		"<MinNumberOfMeetingsPerDay>2</MinNumberOfMeetingsPerDay><MaxNumberOfMeetingsPerDay>4</MaxNumberOfMeetingsPerDay>"
		"<MeetingDurationProbability><MeetingDuration>PT30M</MeetingDuration><Probability>0.5</Probability></MeetingDurationProbability>"
		"<MeetingDurationProbability><MeetingDuration>PT60M</MeetingDuration><Probability>0.5</Probability></MeetingDurationProbability>"
		"</MeetingEvent></Space>"
		"<Space ID=\"Other_1\"><Type>Other</Type></Space>"
		"</Spaces></Building></Buildings><Occupants>" + occupants + "</Occupants>"
		"<Behaviors><MovementBehavior ID=\"Staff\"><SeasonType>All</SeasonType><DayofWeek>Weekdays</DayofWeek><RandomMovementEvent>" +
		stay("OwnOffice", "60", "60") + stay("OtherOffice", "10", "20") + stay("MeetingRoom", "20", "60") +
		stay("AuxRoom", "8", "10") + stay("Outdoor", "2", "10") + "</RandomMovementEvent>" +
		transition("Arrival", "08:00:00", "08:30:00") + transition("Departure", "17:00:00", "17:30:00") +
		"</MovementBehavior></Behaviors></OccupantBehavior>");
}

static void writeObCoSim(const string& seedElement) {
	writeFile(OBCOSIM,
		"<?xml version=\"1.0\"?><CoSimulationParameters><SpaceNameMapping><obXML_SpaceID>Office_1</obXML_SpaceID>"
		"<FMU_InstanceName>Office_1</FMU_InstanceName></SpaceNameMapping><SimulationSettings><IsLeapYear>No</IsLeapYear>"
		"<DayofWeekForStartDay>Monday</DayofWeekForStartDay><IsDebugMode>No</IsDebugMode>"
		"<DoMovementCalculation>Yes</DoMovementCalculation><StartMonth>1</StartMonth><StartDay>1</StartDay>"
		"<EndMonth>1</EndMonth><EndDay>5</EndDay><NumberofTimestepsPerHour>6</NumberofTimestepsPerHour>" +
		seedElement + "</SimulationSettings></CoSimulationParameters>");
}

enum Result { OK = 0, SEED_ERROR = 1, OTHER_ERROR = 2 };

/// Run one case in its own process, because the engine keeps a list of used IDs for the whole
/// process and so can only read one obXML file per process.
/// priorDraws changes the state of rand() before the settings are read, like a different start time would.
static Result runCase(const string& seedElement, int priorDraws, bool simulate) {
	writeObCoSim(seedElement);
	std::remove(OUTPUT.c_str());
	pid_t pid = fork();
	if (pid == 0) {
		string error;
		OB::OccupantBehavior ob;
		std::srand(1000 + priorDraws);
		for (int i = 0; i < priorDraws; i++) std::rand();
		bool ok = ob.readObXML(OBXML, error) && ob.readObCoSim(OBCOSIM, error) &&
			(!simulate || ob.performMovementCalculation(PREFIX, error));
		if (ok) _exit(OK);
		if (error.find("Wrong value for RandomSeed") != string::npos) _exit(SEED_ERROR);
		std::cerr << error;
		_exit(OTHER_ERROR);
	}
	int status = 0;
	if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return OTHER_ERROR;
	return (Result)WEXITSTATUS(status);
}

/// Return the location of each occupant at each time step, or an empty string if the run fails
static string simulate(const string& seedElement, int priorDraws) {
	return runCase(seedElement, priorDraws, true) == OK ? readFile(OUTPUT) : "";
}

static Result readSettings(const string& seedElement) {
	return runCase(seedElement, 0, false);
}

int main() {
	std::cout.setstate(std::ios::failbit); // hide the progress messages of the engine
	writeObXML();

	string first = simulate("<RandomSeed>42</RandomSeed>", 0);
	check(!first.empty(), "a run with a RandomSeed completes");
	check(first == simulate("<RandomSeed>42</RandomSeed>", 7), "the same seed gives the same results");
	string second = simulate("<RandomSeed>43</RandomSeed>", 0);
	check(!second.empty() && first != second, "a different seed gives different results");

	string unseeded = simulate("", 0);
	check(!unseeded.empty(), "a run without a RandomSeed still completes");
	string unseededAgain = simulate("", 7);
	check(!unseededAgain.empty() && unseeded != unseededAgain, "without a RandomSeed, the generator is not reset");

	check(readSettings("<RandomSeed>0</RandomSeed>") == OK, "0 is accepted");
	check(readSettings("<RandomSeed>4294967295</RandomSeed>") == OK, "the largest seed is accepted");
	check(readSettings("<RandomSeed>4294967296</RandomSeed>") == SEED_ERROR, "a seed above the range is rejected");
	check(readSettings("<RandomSeed>-1</RandomSeed>") == SEED_ERROR, "a negative seed is rejected");
	check(readSettings("<RandomSeed>abc</RandomSeed>") == SEED_ERROR, "text is rejected");
	check(readSettings("<RandomSeed></RandomSeed>") == SEED_ERROR, "an empty seed is rejected");

	const char* suffixes[] = { "_obXML.xml", "_obCoSim.xml", "_by_Occupant.csv", ".csv", "_IDF.csv", "_IDF.idf" };
	for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) std::remove((PREFIX + suffixes[i]).c_str());

	std::cerr << (failures == 0 ? "All tests passed.\n" : "Some tests failed.\n");
	return failures == 0 ? 0 : 1;
}
