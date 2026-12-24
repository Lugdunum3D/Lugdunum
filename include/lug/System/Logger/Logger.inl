namespace priv {

// Keep native fmt formatting where available, including numeric format specifiers.
// Older Lugdunum types (e.g. VkResult) provide their text via operator<<.
template<typename T>
inline std::enable_if_t<fmt::is_formattable<T>::value, const T&> logArgument(const T& value) {
    return value;
}

template<typename T>
inline std::enable_if_t<!fmt::is_formattable<T>::value, decltype(fmt::streamed(std::declval<const T&>()))>
logArgument(const T& value) {
    return fmt::streamed(value);
}

} // namespace priv

template<typename T>
inline void Logger::log(Level lvl, const T& msg) {
    try {
        priv::Message logMsg(_name, lvl);
        fmt::format_to(std::back_inserter(logMsg.raw), "{}", priv::logArgument(msg));
        handle(logMsg);
    } catch (const std::exception& ex) {
        defaultErrHandler(ex);
    }
}

template<typename... Args, typename T>
inline void Logger::log(Level lvl, const T& fmt, Args&&... args) {
    try {
        priv::Message logMsg(_name, lvl);
        fmt::format_to(std::back_inserter(logMsg.raw), fmt::runtime(fmt), priv::logArgument(args)...);
        handle(logMsg);
    } catch (const std::exception& ex) {
        defaultErrHandler(ex);
    }
}

template<typename T, typename... Args>
inline void Logger::debug(const T& fmt, Args&&... args) {
    log(Level::Debug, fmt, std::forward<Args>(args)...);
}

template<typename T, typename... Args>
inline void Logger::info(const T& fmt, Args&&... args) {
    log(Level::Info, fmt, std::forward<Args>(args)...);
}

template<typename T, typename... Args>
inline void Logger::warn(const T& fmt, Args&&... args) {
    log(Level::Warning, fmt, std::forward<Args>(args)...);
}

template<typename T, typename... Args>
inline void Logger::error(const T& fmt, Args&&... args) {
    log(Level::Error, fmt, std::forward<Args>(args)...);
}

template<typename T, typename... Args>
inline void Logger::fatal(const T& fmt, Args&&... args) {
    log(Level::Fatal, fmt, std::forward<Args>(args)...);
}

template<typename T, typename... Args>
inline void Logger::assrt(const T& fmt, Args&&... args) {
    log(Level::Assert, fmt, std::forward<Args>(args)...);
}


inline Logger* makeLogger(const std::string& loggerName) {
    std::unique_ptr<Logger> logger = std::make_unique<Logger>(loggerName);
    Logger* loggerRawPtr = logger.get();
    LoggingFacility::registerLogger(loggerName, std::move(logger));
    return loggerRawPtr;
}
