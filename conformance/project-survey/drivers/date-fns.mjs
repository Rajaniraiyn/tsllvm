import { addDays, differenceInCalendarDays, eachDayOfInterval, format, formatISO, isWeekend, parseISO, startOfMonth, endOfMonth, addMonths, formatDistanceStrict } from "date-fns";
const start = parseISO("2024-02-27T10:30:00Z");
console.log(formatISO(addDays(start, 3)), differenceInCalendarDays(parseISO("2025-01-01"), start));
console.log(eachDayOfInterval({ start, end: addDays(start, 4) }).map((d) => format(d, "EEE yyyy-MM-dd")).join(", "));
console.log(format(start, "PPPPpppp"), format(start, "do MMMM yyyy, h:mm a"));
console.log(isWeekend(addDays(start, 5)), format(startOfMonth(addMonths(start, 1)), "yyyy-MM-dd"), format(endOfMonth(start), "yyyy-MM-dd"));
console.log(formatDistanceStrict(start, addDays(start, 45)));
